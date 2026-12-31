#include "missioneditor/backgroundimport.h"

#include "bmpman/bmpman.h"
#include "cfile/cfile.h"
#include "graphics/light.h"
#include "lighting/lighting_profiles.h"
#include "math/bitarray.h"
#include "model/animation/modelanimation.h"
#include "nebula/neb.h"
#include "nebula/neblightning.h"
#include "parse/parselo.h"
#include "starfield/nebula.h"

#include <algorithm>

extern void parse_one_background(background_t* background);

namespace {

// required_string() ends the program if the string is missing, which is not acceptable for a file that the user picks
void expect_string(const char* token)
{
	if (!optional_string(token)) {
		throw parse::ParseException(SCP_string("Missing required token: ") + token);
	}
}

// Moves past a free text block, because its lines can look like settings. Does nothing if there is no such block.
void skip_text_block(const char* start, const char* end)
{
	char* saved_mp = Mp;
	if (skip_to_string(start) != 1 || skip_to_string(end) != 1) {
		Mp = saved_mp;
	}
}

// Finds a setting between section_start and the next section, in any order. Returns whether the setting exists.
bool find_setting(char* section_start, const char* token)
{
	Mp = section_start;
	return skip_to_string(token, "#") == 1;
}

int find_name(const char* const* names, int count, const char* name)
{
	for (int i = 0; i < count; ++i) {
		if (!stricmp(names[i], name)) {
			return i;
		}
	}
	return -1;
}

void read_mission_info(mission_background_settings& s)
{
	if (skip_to_string("#Mission Info") != 1) {
		throw parse::ParseException("The file has no #Mission Info section");
	}
	skip_text_block("$Notes:", "$End Notes:");
	skip_text_block("$Mission Desc:", "$end_multi_text");
	char* const start = Mp;

	if (find_setting(start, "+Flags:")) {
		flagset<Mission::Mission_Flags> flags;
		stuff_flagset(&flags);
		s.subspace = flags[Mission::Mission_Flags::Subspace];
		s.fullneb = flags[Mission::Mission_Flags::Fullneb];
		s.toggle_ship_trails = flags[Mission::Mission_Flags::Toggle_ship_trails];
		s.fullneb_background_bitmaps = flags[Mission::Mission_Flags::Fullneb_background_bitmaps];
		s.fog_color_override = flags[Mission::Mission_Flags::Neb2_fog_color_override];
	}

	if (find_setting(start, "+NebAwacs:")) {
		stuff_float(&s.neb2_awacs);
	}
	if (find_setting(start, "+Storm:")) {
		stuff_string(s.storm_name, F_NAME);
	}

	if (find_setting(start, "+Fog Near Mult:")) {
		stuff_float(&s.fog_legacy_near_mult);
	}
	if (find_setting(start, "+Fog Far Mult:")) {
		stuff_float(&s.fog_legacy_far_mult);
	}

	neb2_get_default_fog(&s.fog_near_distance, &s.fog_1000m_visibility, &s.fog_skybox_clip_distance, &s.fog_clip_distance);
	const std::pair<const char*, float*> modern_fog[] = {
		{"+Fog 1000m Visibility:", &s.fog_1000m_visibility},
		{"+Fog Near Distance:", &s.fog_near_distance},
		{"+Fog Skybox Clip Distance:", &s.fog_skybox_clip_distance},
		{"+Fog Clip Distance:", &s.fog_clip_distance},
	};
	for (const auto& [token, value] : modern_fog) {
		if (find_setting(start, token)) {
			stuff_float(value);
			s.fog_save_legacy_values = false;
		}
	}
	if (s.fog_save_legacy_values) {
		neb2_convert_legacy_fog(s.fog_legacy_near_mult, s.fog_legacy_far_mult,
			&s.fog_near_distance, &s.fog_1000m_visibility, &s.fog_skybox_clip_distance, &s.fog_clip_distance);
	}

	if (find_setting(start, "$Skybox Model:")) {
		stuff_string(s.skybox_model, F_NAME);
	}
	if (find_setting(start, "$Skybox Model Animations:")) {
		stuff_string_list(s.skybox_animations);
	}
	if (find_setting(start, "$Skybox Model Moveables:")) {
		stuff_string_list(s.skybox_moveables);
	}
	if (find_setting(start, "+Skybox Orientation:")) {
		stuff_matrix(&s.skybox_orientation);
	}
	if (find_setting(start, "+Skybox Flags:")) {
		stuff_int(&s.skybox_flags);
	}

	if (find_setting(start, "$Lighting Profile:")) {
		stuff_string(s.lighting_profile_name, F_NAME);
	}
	if (s.lighting_profile_name.empty()) {
		s.lighting_profile_name = lighting_profiles::default_name();
	}

	Mp = start;
}

// This has the same order as parse_bitmaps()
void read_background_section(mission_background_settings& s)
{
	if (skip_to_string("#Background bitmaps") != 1) {
		throw parse::ParseException("The file has no #Background bitmaps section");
	}

	expect_string("$Num stars:");
	stuff_int(&s.num_stars);
	CLAMP(s.num_stars, 0, MAX_STARS);

	expect_string("$Ambient light level:");
	stuff_int(&s.ambient_light_level);
	if (s.ambient_light_level == 0) {
		s.ambient_light_level = DEFAULT_AMBIENT_LIGHT_LEVEL;
	}

	// all poofs are on by default
	s.poofs.assign(Poof_info.size(), true);

	bool neb2 = false;
	if (optional_string("+Neb2:")) {
		neb2 = true;
		stuff_string(s.neb2_texture_name, F_NAME);
	}
	if (optional_string("+Neb2Color:")) {
		neb2 = true;
		int color[3] = {0, 0, 0};
		stuff_int_list(color, 3, ParseLookupType::RAW_INTEGER_TYPE);
		for (int i = 0; i < 3; ++i) {
			s.fog_color[i] = static_cast<ubyte>(color[i]);
		}
		s.fog_color_override = true;
	}
	if (neb2) {
		if (optional_string("+Neb2Flags:")) {
			int bits;
			stuff_int(&bits);
			SCP_vector<ubyte> array(calculate_num_bytes(Poof_info.size()), 0);
			bit_array_set_from_int(array.data(), Poof_info.size(), bits);
			for (size_t i = 0; i < Poof_info.size(); ++i) {
				s.poofs[i] = get_bit(array.data(), i) != 0;
			}
		}
		if (optional_string("+Neb2 Poofs List:")) {
			SCP_vector<SCP_string> names;
			stuff_string_list(names);
			for (size_t i = 0; i < Poof_info.size(); ++i) {
				s.poofs[i] = std::any_of(names.begin(), names.end(),
					[i](const SCP_string& name) { return lcase_equal(name, Poof_info[i].name); });
			}
		}
	}

	if (optional_string("+Nebula:")) {
		char name[MAX_FILENAME_LEN];
		stuff_string(name, F_NAME, MAX_FILENAME_LEN);
		// a full nebula replaces the old nebula
		if (!s.fullneb) {
			s.nebula_index = find_name(Nebula_filenames, NUM_NEBULAS, name);
			if (s.nebula_index < 0) {
				Warning(LOCATION, "Unknown nebula %s!", name);
			}
		}
		if (optional_string("+Color:")) {
			stuff_string(name, F_NAME, MAX_FILENAME_LEN);
			const int palette = find_name(Nebula_colors, NUM_NEBULA_COLORS, name);
			if (palette >= 0) {
				s.nebula_palette = palette;
			} else {
				Warning(LOCATION, "Unknown nebula color %s!", name);
			}
		}
		if (optional_string("+Pitch:")) {
			stuff_int(&s.nebula_pitch);
		}
		if (optional_string("+Bank:")) {
			stuff_int(&s.nebula_bank);
		}
		if (optional_string("+Heading:")) {
			stuff_int(&s.nebula_heading);
		}
	}

	// a retail mission has one background and no "$Bitmap List:"
	while (optional_string("$Bitmap List:") || check_for_string("$Sun:") || check_for_string("$Starbitmap:")) {
		s.backgrounds.emplace_back();
		parse_one_background(&s.backgrounds.back());
	}
	if (s.backgrounds.empty()) {
		s.backgrounds.emplace_back();
		s.backgrounds.back().flags.set(Starfield::Background_Flags::Corrected_angles_in_mission_file);
	}

	if (optional_string("$Environment Map:")) {
		stuff_string(s.envmap_name, F_NAME);
	}
}

// Writes the names in the format of the mission file, for the functions that read the names from the parse text
SCP_string make_string_list(const SCP_vector<SCP_string>& names)
{
	SCP_string list = "( ";
	for (const auto& name : names) {
		list += "\"" + name + "\" ";
	}
	return list + ")\n";
}

void apply_skybox(const mission_background_settings& s)
{
	// release the old skybox first, because it uses the old animations, and because the same model is otherwise not loaded again
	stars_set_background_model(nullptr, nullptr);

	strncpy_s(The_mission.skybox_model, s.skybox_model.c_str(), MAX_FILENAME_LEN - 1);
	The_mission.skybox_orientation = s.skybox_orientation;
	The_mission.skybox_flags = s.skybox_flags;

	The_mission.skybox_model_animations = animation::ModelAnimationSet();
	if (!s.skybox_animations.empty()) {
		SCP_string list = make_string_list(s.skybox_animations);
		PauseParseGuard guard(list.data(), "skybox animations");
		animation::ModelAnimationParseHelper::parseAnimsetInfo(The_mission.skybox_model_animations, 'b', The_mission.name);
	}
	if (!s.skybox_moveables.empty()) {
		SCP_string list = make_string_list(s.skybox_moveables);
		PauseParseGuard guard(list.data(), "skybox moveables");
		animation::ModelAnimationParseHelper::parseMoveablesetInfo(The_mission.skybox_model_animations);
	}

	// model_load() needs the extension
	SCP_string model = s.skybox_model;
	if (!model.empty() && model.find('.') == SCP_string::npos) {
		model += ".pof";
	}
	stars_set_background_model(model.c_str(), nullptr, The_mission.skybox_flags);
	stars_set_background_orientation(&The_mission.skybox_orientation);
}

} // namespace

bool read_mission_background_settings(const char* pathname, mission_background_settings& settings, SCP_string* error)
{
	auto fail = [&](const SCP_string& reason) {
		mprintf(("Unable to import the background of '%s'!  Error message = %s.\n", pathname, reason.c_str()));
		if (error != nullptr) {
			*error = reason;
		}
		return false;
	};

	CFILE* file = cfopen(pathname, "rb");
	const size_t file_len = (file != nullptr) ? static_cast<size_t>(std::max(cfilelength(file), 0)) : 0;
	if (file != nullptr) {
		cfclose(file);
	}
	if (file_len == 0) {
		return fail("The file is missing or empty");
	}

	// our own buffers, because saving takes the open mission's comments from Parse_text_raw; sized as in
	// read_mission_identity()
	const size_t raw_len = file_len + file_len / 7 + 16;
	SCP_vector<char> text_raw(raw_len, '\0');
	SCP_vector<char> text(Unicode_text_mode ? raw_len : raw_len * 2, '\0');

	PauseParseGuard guard(text.data(), pathname);
	try {
		read_file_text(pathname, CF_TYPE_ANY, text.data(), text_raw.data());

		mission_background_settings result;
		read_mission_info(result);
		read_background_section(result);
		settings = std::move(result);
	} catch (const parse::ParseException& e) {
		return fail(e.what());
	}
	return true;
}

void apply_mission_background_settings(const mission_background_settings& s, int source_index, int dest_index)
{
	Assertion(SCP_vector_inbounds(s.backgrounds, source_index), "Invalid source background %d!", source_index);
	Assertion(SCP_vector_inbounds(Backgrounds, dest_index), "Invalid destination background %d!", dest_index);

	Backgrounds[dest_index] = s.backgrounds[source_index];

	Num_stars = s.num_stars;
	The_mission.ambient_light_level = s.ambient_light_level;
	gr_set_ambient_light(s.ambient_light_level & 0xff, (s.ambient_light_level >> 8) & 0xff, (s.ambient_light_level >> 16) & 0xff);

	The_mission.lighting_profile_name = s.lighting_profile_name;
	lighting_profiles::switch_to(s.lighting_profile_name);

	// the renderer loads the map of the mission if there is none
	strncpy_s(The_mission.envmap_name, s.envmap_name.c_str(), MAX_FILENAME_LEN - 1);
	ENVMAP = -1;

	The_mission.flags.set(Mission::Mission_Flags::Subspace, s.subspace);
	The_mission.flags.set(Mission::Mission_Flags::Fullneb, s.fullneb);
	The_mission.flags.set(Mission::Mission_Flags::Toggle_ship_trails, s.toggle_ship_trails);
	The_mission.flags.set(Mission::Mission_Flags::Fullneb_background_bitmaps, s.fullneb_background_bitmaps);
	The_mission.flags.set(Mission::Mission_Flags::Neb2_fog_color_override, s.fog_color_override);

	Neb2_awacs = s.neb2_awacs;
	strncpy_s(Mission_parse_storm_name, s.storm_name.c_str(), NAME_LENGTH - 1);
	strncpy_s(Neb2_texture_name, s.neb2_texture_name.c_str(), MAX_FILENAME_LEN - 1);
	if (s.fog_color_override) {
		std::copy(std::begin(s.fog_color), std::end(s.fog_color), std::begin(Neb2_fog_color));
	}
	if (Neb2_poof_flags) {
		clear_all_bits(Neb2_poof_flags.get(), Poof_info.size());
		for (size_t i = 0; i < std::min(s.poofs.size(), Poof_info.size()); ++i) {
			if (s.poofs[i]) {
				set_bit(Neb2_poof_flags.get(), i);
			}
		}
	}
	Neb2_fog_save_legacy_values = s.fog_save_legacy_values;
	Neb2_fog_legacy_near_mult = s.fog_legacy_near_mult;
	Neb2_fog_legacy_far_mult = s.fog_legacy_far_mult;
	Neb2_fog_near_distance = s.fog_near_distance;
	Neb2_fog_1000m_visibility = s.fog_1000m_visibility;
	Neb2_fog_skybox_clip_distance = s.fog_skybox_clip_distance;
	Neb2_fog_clip_distance = s.fog_clip_distance;

	Nebula_index = s.nebula_index;
	Mission_palette = s.nebula_palette;
	Nebula_pitch = s.nebula_pitch;
	Nebula_bank = s.nebula_bank;
	Nebula_heading = s.nebula_heading;
	nebula_init(Nebula_index, Nebula_pitch, Nebula_bank, Nebula_heading);

	apply_skybox(s);
	stars_load_background(dest_index);
}
