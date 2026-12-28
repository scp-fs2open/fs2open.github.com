#pragma once

#include "graphics/lens_flare.h"

#include <complex>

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

// Find the ghosts of a lens. Returns false (without ghosts) if the prescription is unusable, and
// then sets *reason.
bool lens_flare_precompute(lens_system& lens, SCP_string* reason = nullptr);

// Normal-incidence reflectance of an interface n1 -> n2 at lambda_nm, with a quarter-wave AR
// coating tuned to lambda0_nm (0 = uncoated). The coating index is max(1.38, sqrt(n1*n2)).
float lens_flare_fresnel_reflectance(float n1, float n2, float lambda0_nm, float lambda_nm);

// In-place radix-2 2D FFT of a size x size complex grid. The size must be a power of two.
void lens_flare_fft2d(SCP_vector<std::complex<float>>& data, int size, bool inverse);

// Render only the iris mask, without the starburst.
void lens_flare_generate_aperture_mask(const lens_aperture& ap, lens_flare_textures* out);

// The iris and starburst textures for a lens, from a cache of one iris. Returns nullptr for an
// invalid index. A different lens with an equal iris keeps the cached textures.
const lens_flare_textures* lens_flare_get_textures(int lens_idx);

// Increases with each rebuild of the cached textures.
unsigned int lens_flare_get_texture_generation();

// Make the iris mask and the starburst. This is slow: a 512^2 mask and its 2D FFT.
void lens_flare_generate_textures(const lens_aperture& ap, lens_flare_textures* out);

// Parse all lens tables into `systems` and precompute the ghosts. `default_lens_name` gets the
// "$Default Lens:" without a check that the lens exists.
void lens_flare_parse_tables(SCP_vector<lens_system>& systems, SCP_string& default_lens_name);

} // namespace graphics
