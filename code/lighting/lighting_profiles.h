// clang-format on
#pragma once

#include "globalincs/adjustment.h"
#include "globalincs/vmallocator.h"
#include "graphics/light.h"

#include <algorithm>
#include <array>

#include <optional>


namespace lighting_profiles {
// This file handles the profiles.tbl and -ltp.tbm files. The purpose of these files is to provide control over the HDR
// lighting pipeline and enviroment, and related matters.

// Tonemapping options, aside from the previous standard UC2, pulled from wookiejedi and qazwsxal's
// work on testing them for FSO, which itself was based on these references:
// https://64.github.io/tonemapping/ Delta - Blog by 64: Tone Mapping
// http://filmicworlds.com/blog/filmic-tonemapping-operators/ Filmic Worlds: Filmic Tonemapping Operators by John Hable

enum class TonemapperAlgorithm : int
{
	Invalid = -1,
	Linear = 0,
	Uncharted = 1,
	Aces = 2,
	Aces_Approx = 3,
	Cineon = 4,
	Reinhard_Jodie = 5,
	Reinhard_Extended = 6,
	PPC = 7,
	PPC_RGB = 8,
	// Display-referred, paper-white-relative. Not an author-selectable choice
	// (see name_to_tonemapper()) -- current_tonemapper() forces this whenever
	// Gr_hdr_output_active is true, overriding whatever the active profile
	// or Lab UI has stored.
	HdrScene = 9
};

struct piecewise_power_curve_values {
	float toe_strength;
	float toe_length;
	float shoulder_strength;
	float shoulder_length;
	float shoulder_angle;
};

struct piecewise_power_curve_intermediates {
	float x0;
	float y0;
	float x1;
	float toe_B;
	float toe_lnA;
	float sh_B;
	float sh_lnA;
	float sh_offsetX;
	float sh_offsetY;
};

class profile {
  public:
	SCP_string name;
	TonemapperAlgorithm tonemapper;
	piecewise_power_curve_values ppc_values;
	float exposure;
	// Screen-space ambient occlusion tuning (only sampled when ssao_enabled(), see
	// graphics/ssao.h). The max radius is in world units. Its large default lets the
	// screen radius (a fraction of the screen height) control the radius, because ship
	// sizes go from a few meters to kilometers. The intensity is an exponent on the
	// occlusion term (1 = physical, >1 darkens, <1 lightens).
	float ssao_max_radius;
	float ssao_screen_radius;
	float ssao_intensity;
	adjustment missile_light_brightness;
	adjustment missile_light_radius;
	adjustment laser_light_brightness;
	adjustment laser_light_radius;
	adjustment beam_light_brightness;
	adjustment beam_light_radius;

	adjustment tube_light_brightness;
	adjustment tube_light_radius;
	adjustment point_light_brightness;
	adjustment point_light_radius;
	adjustment cone_light_brightness;
	adjustment cone_light_radius;
	adjustment directional_light_brightness;
	adjustment ambient_light_brightness;
	// Strictly speaking this should be handled by postproc but we need something for the non-postproc people.
	adjustment overall_brightness;
	adjustment cockpit_light_radius_modifier;
	adjustment cockpit_light_intensity_modifier;
	float glow_map_intensity;
	std::optional<float> glow_map_hdr_multiplier;

	void reset();
	profile& operator=(const profile& rhs);
	void parse(const char* filename, const SCP_string& profile_name, const SCP_string& end_tag);

  private:
};

const SCP_string &default_name();
const SCP_string& non_mission_name();
const profile* current();
enum TonemapperAlgorithm name_to_tonemapper(SCP_string name);
SCP_string tonemapper_to_name(TonemapperAlgorithm tnm);
void load_profiles();
TonemapperAlgorithm current_tonemapper();
const piecewise_power_curve_values& current_piecewise_values();
piecewise_power_curve_intermediates current_piecewise_intermediates();
piecewise_power_curve_intermediates calc_intermediates(piecewise_power_curve_values input);
float current_exposure();
// caps the values a mod sets; an HDR multiplier derived from the intensity can be twice as high
constexpr float MAX_GLOW_MAP_VALUE = 100.0f;
static_assert(MAX_GLOW_MAP_VALUE * (2.0f * MAX_GLOW_MAP_VALUE) < 65504.0f, "The brightest glow must fit the 16-bit float emissive buffer!");

/**
 * @brief Checks a glow value that was just parsed, with a warning if it can't be used as written
 *
 * @param value The parsed value
 * @param key The option it was given for
 *
 * @returns The value within 0 and MAX_GLOW_MAP_VALUE, or nullopt if it isn't a number
 */
std::optional<float> check_glow_map_value(float value, const char* key);

float current_glow_map_intensity();
float current_glow_map_hdr_multiplier(float intensity);
float current_ssao_max_radius();
float current_ssao_screen_radius();
float current_ssao_intensity();
void lab_set_exposure(float exIn);
void lab_set_ssao_max_radius(float radius);
void lab_set_ssao_screen_radius(float radius);
void lab_set_ssao_intensity(float intensity);
void lab_set_tonemapper(TonemapperAlgorithm tnin);
void lab_set_ppc(const piecewise_power_curve_values &ppcin);
const piecewise_power_curve_values &lab_get_ppc();
float lab_get_light();
void lab_set_light(float in);
float lab_get_ambient();
void lab_set_ambient(float in);
float lab_get_emissive();
void lab_set_emissive(float in);
SCP_vector<SCP_string> list_profiles();
void switch_to(const SCP_string& name);
void switch_to_non_mission();

// Use the tech room profile and then automatically
// remove it on destruction. The ambient light is put back as well,
// because the rooms drawn with this profile set their own.
class set_non_mission_profile {
  public:
	set_non_mission_profile() : _old_profile_name(current()->name)
	{
		std::copy(std::begin(gr_light_ambient), std::end(gr_light_ambient), _old_ambient.begin());
		switch_to_non_mission();
	}

	~set_non_mission_profile()
	{
		switch_to(_old_profile_name);
		std::copy(_old_ambient.begin(), _old_ambient.end(), std::begin(gr_light_ambient));
	}

  private:
	SCP_string _old_profile_name;
	std::array<float, 4> _old_ambient{};
};
} // namespace lighting_profiles
