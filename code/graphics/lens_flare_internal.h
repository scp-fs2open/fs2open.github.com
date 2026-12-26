#pragma once

#include "graphics/lens_flare.h"

// Private interface between the lens-flare files:
//
//   lens_flare.cpp            module state, camera lens, texture cache, per-frame build
//   lens_flare_optics.cpp     ray-transfer matrices, ghosts, coated-Fresnel reflectance
//   lens_flare_aperture.cpp   iris mask and starburst
//   lens_flare_table.cpp      lens_flares.tbl / *-lens.tbm parsing

namespace graphics {

// One light that the camera images in this frame.
struct flare_source {
	// Direction from the eye
	vec3d pos = {{{0.0f, 0.0f, 1.0f}}};

	vec3d color = {{{1.0f, 1.0f, 1.0f}}}; // linear rgb, 0..1
	float intensity = 0.0f;               // multiplies the colour, and includes all fades

	// Diagnostics for the lab, see lens_flare_draw
	float visibility = 0.0f;
	int index = -1;
};

// Fraunhofer C / d / F lines (red / green / blue), in micrometers
constexpr float Wavelengths_um[3] = {0.65627f, 0.58756f, 0.48613f};

// Make the iris mask and the starburst. This is slow: a 512^2 mask and its 2D FFT.
void lens_flare_generate_textures(const lens_aperture& ap, lens_flare_textures* out);

// Parse all lens tables into `systems` and precompute the ghosts. `default_lens_name` gets the
// "$Default Lens:" without a check that the lens exists.
void lens_flare_parse_tables(SCP_vector<lens_system>& systems, SCP_string& default_lens_name);

} // namespace graphics
