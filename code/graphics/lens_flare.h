#pragma once

#include "globalincs/pstypes.h"

#include <complex>
#include <memory>
#include <optional>

// Physically-based lens flares (Lee & Eisemann 2013 matrix approximation).
//
// A lens system is an ordered stack of spherical surfaces from lens_flares.tbl or a
// *-lens.tbm. Each ordered pair of refractive surfaces makes one two-reflection "ghost"
// image of the aperture. The table load reduces each ghost to a few paraxial ray-transfer
// matrices, so the render backends draw only one textured quad for each ghost.
//
// One lens is mounted as the camera lens. Without a lens, nothing changes.

namespace graphics {

namespace generic_data {
struct lens_flare_data; // graphics/util/uniform_structs.h
}

struct lens_surface {
	float radius = 0.0f;              // signed curvature radius in mm, 0 = flat
	float thickness = 0.0f;           // distance to the next surface in mm
	float n = 1.0f;                   // refractive index behind the surface (1.0 = air)
	float abbe = 0.0f;                // Abbe V-number for dispersion, 0 = dispersion-free
	float coating_wavelength = -1.0f; // AR coating tuning in nm; < 0 = use lens default, 0 = uncoated
	bool is_stop = false;             // aperture stop (flat, non-refracting)
};

// The iris is a stack of multiplicative layers, rendered into one R8 transmission mask.
// The same mask makes the ghosts and the starburst. A layer with strength 0 is off.
//
// The texture cache compares irises by value, so add each new field to operator==.

// Diffraction grating around the rim: radial ridges that add spikes to the starburst.
struct lens_aperture_grating {
	float strength = 0.0f;
	float density = 0.5f; // fraction of the 360 possible ridges
	float length = 0.5f;  // how far in the ridges reach, as a fraction of the iris radius
	float width = 0.25f;  // ridge width as a duty cycle of the spacing between ridges
	float softness = 0.0f;

	bool operator==(const lens_aperture_grating& o) const
	{
		return strength == o.strength && density == o.density && length == o.length && width == o.width &&
			   softness == o.softness;
	}
	bool operator!=(const lens_aperture_grating& o) const { return !(*this == o); }
};

// Scratches on the glass: slivers with a random position and orientation.
struct lens_aperture_scratches {
	float strength = 0.0f;
	float density = 0.5f; // fraction of the 1000 possible scratches
	float length = 0.5f;
	float width = 0.25f;
	float rotation = 0.0f;           // degrees
	float rotation_variation = 0.0f; // 0 = all parallel, 1 = fully random
	float softness = 0.0f;

	bool operator==(const lens_aperture_scratches& o) const
	{
		return strength == o.strength && density == o.density && length == o.length && width == o.width &&
			   rotation == o.rotation && rotation_variation == o.rotation_variation && softness == o.softness;
	}
	bool operator!=(const lens_aperture_scratches& o) const { return !(*this == o); }
};

// Dust on the glass: specks with a random position.
struct lens_aperture_dust {
	float strength = 0.0f;
	float density = 0.5f; // fraction of the 1000 possible specks
	float radius = 0.5f;
	float softness = 0.0f;

	bool operator==(const lens_aperture_dust& o) const
	{
		return strength == o.strength && density == o.density && radius == o.radius && softness == o.softness;
	}
	bool operator!=(const lens_aperture_dust& o) const { return !(*this == o); }
};

// The mask generator does a loop over the blades for each pixel, so the count needs a limit.
constexpr int MAX_LENS_APERTURE_BLADES = 64;

struct lens_aperture {
	int blades = 6;         // fewer than 3 = round iris, limited to MAX_LENS_APERTURE_BLADES
	float rotation = 0.0f;  // degrees
	float curvature = 0.0f; // -1 = concave .. 0 = straight .. 1 = circular
	// Edge feather, as a fraction of the iris radius. The default is also the minimum of the
	// generator (a ramp of 2 pixels). A soft edge makes the starburst spikes weaker.
	float softness = 0.0039f;

	lens_aperture_grating grating;
	lens_aperture_scratches scratches;
	lens_aperture_dust dust;

	bool operator==(const lens_aperture& o) const
	{
		return blades == o.blades && rotation == o.rotation && curvature == o.curvature &&
			   softness == o.softness && grating == o.grating && scratches == o.scratches && dust == o.dust;
	}
	bool operator!=(const lens_aperture& o) const { return !(*this == o); }
};

// One two-reflection ghost, for each wavelength (0 = red 656nm, 1 = green 588nm, 2 = blue 486nm).
// The matrices are row-major 2x2 ray-transfer matrices for [height; angle] column vectors.
struct lens_flare_ghost {
	float ma[3][4];       // entrance plane -> aperture stop (last stop crossing)
	float ms[3][4];       // aperture stop -> sensor plane
	float reflectance[3]; // product of the two (coated) Fresnel reflectances
	int surf_first = -1;  // surface indices of the reflection pair (diagnostics)
	int surf_second = -1;
};

// The textures of one iris, made on the CPU. Each render backend uploads them.
struct lens_flare_textures {
	int aperture_size = 0;
	SCP_vector<ubyte> aperture; // R8 iris transmission mask
	int starburst_size = 0;
	SCP_vector<float> starburst; // RGBA32F Fraunhofer starburst
};

// The anamorphic streak: the long flare of a cylindrical element. It stays horizontal
// wherever the source is, so it is a separate quad and not a stretched starburst.
struct lens_streak {
	float strength = 0.0f;                // 0 = off
	float length = 1.0f;                  // half-length as a fraction of the sensor width
	float thickness = 0.02f;              // as a fraction of the length, so 0.02 = 50:1
	float tint[3] = {0.35f, 0.55f, 1.0f}; // multiplies the colour of the source

	bool operator==(const lens_streak& o) const
	{
		return strength == o.strength && length == o.length && thickness == o.thickness &&
			   tint[0] == o.tint[0] && tint[1] == o.tint[1] && tint[2] == o.tint[2];
	}
	bool operator!=(const lens_streak& o) const { return !(*this == o); }
};

// The squeeze is the width of a flare footprint relative to its height, 1.0 = spherical. It
// changes the footprints only. The positions of the ghosts and the iris stay the same.
struct lens_anamorphic {
	float squeeze = 1.0f;
	lens_streak streak;

	bool operator==(const lens_anamorphic& o) const { return squeeze == o.squeeze && streak == o.streak; }
	bool operator!=(const lens_anamorphic& o) const { return !(*this == o); }
};

// The $Intensity: of a lens that does not table one
constexpr float LENS_DEFAULT_INTENSITY = 0.2f;

// A lens as the tables declare it.
struct lens_system {
	SCP_string name;

	// The prescription. Nothing overrides it.
	SCP_vector<lens_surface> surfaces;
	float entrance_radius = 10.0f;     // entrance pupil (front element) radius, mm
	float aperture_radius = 5.0f;      // iris half-opening, mm
	float sensor_width = 36.0f;        // film-gate width, mm
	float coating_wavelength = 540.0f; // default AR coating tuning, nm (0 = uncoated)

	// The tabled look. lens_overrides can replace each value.
	lens_aperture aperture;
	lens_anamorphic anamorphic;
	float intensity = LENS_DEFAULT_INTENSITY;
	bool starburst = true;
	float starburst_scale = 1.0f;
	bool keep_sun_bitmap = false; // draw the sun bitmap and its glow at full strength, also with a starburst
	int max_ghosts = 40;

	// Filled by lens_flare_precompute(). The ghosts are in order of brightness, so
	// max_ghosts selects the first ones.
	SCP_vector<lens_flare_ghost> ghosts;
	float efl = 50.0f; // effective focal length (green), mm
	float bfd = 40.0f; // back focal distance last surface -> sensor (green), mm
};

// The most ghosts that the uniform block of one source can hold, without the slots of the
// starburst and the streak. lens_flare.cpp does a static_assert of this value.
constexpr int MAX_LENS_FLARE_GHOSTS = 62;

// Changes to the look of the camera, from the lab. An unset field keeps the value of the
// mounted lens.
struct lens_overrides {
	std::optional<lens_aperture> aperture;
	std::optional<lens_anamorphic> anamorphic;
	std::optional<float> intensity;
	std::optional<bool> starburst;
	std::optional<float> starburst_scale;
	std::optional<bool> keep_sun_bitmap;
	std::optional<int> max_ghosts;
	// These two calibrate the energy model, so no lens tables them.
	std::optional<float> ghost_brightness;
	std::optional<float> starburst_brightness;

	bool any() const
	{
		return aperture || anamorphic || intensity || starburst || starburst_scale || keep_sun_bitmap ||
			   max_ghosts || ghost_brightness || starburst_brightness;
	}
	void clear() { *this = lens_overrides(); }

	bool operator==(const lens_overrides& o) const
	{
		return aperture == o.aperture && anamorphic == o.anamorphic && intensity == o.intensity &&
			   starburst == o.starburst && starburst_scale == o.starburst_scale &&
			   keep_sun_bitmap == o.keep_sun_bitmap && max_ghosts == o.max_ghosts &&
			   ghost_brightness == o.ghost_brightness && starburst_brightness == o.starburst_brightness;
	}
	bool operator!=(const lens_overrides& o) const { return !(*this == o); }
};

// The look of the camera: the tabled values of a lens with the overrides applied.
struct lens_settings {
	lens_aperture aperture;
	lens_anamorphic anamorphic;
	float intensity = LENS_DEFAULT_INTENSITY;
	bool starburst = true;
	float starburst_scale = 1.0f;
	bool keep_sun_bitmap = false;
	int max_ghosts = 40;
	float ghost_brightness = 64.0f;
	float starburst_brightness = 1.6f;
};

// Parse lens_flares.tbl and *-lens.tbm (or the embedded default) and precompute the ghosts.
// A second call reloads the tables.
void lens_flare_init();
void lens_flare_close();

// Index of a tabled lens system by name (not case-sensitive), -1 if unknown.
int lens_flare_lookup(const char* name);

int lens_flare_num_systems();
const lens_system* lens_flare_get_system(int lens_idx);

// The overrides in force. Call lens_flare_overrides_changed() after each edit.
lens_overrides& lens_flare_overrides();

// Only a different iris has a cost: a 512^2 mask and its 2D FFT. This function schedules that
// rebuild, and the per-frame update limits how frequently it occurs.
void lens_flare_overrides_changed();

// Whether a scheduled iris rebuild did not occur yet.
bool lens_flare_aperture_edit_pending();

// The values of a lens with the overrides in force. An invalid index gives the defaults.
lens_settings lens_flare_effective_settings(int lens_idx);

// The same, but with the given overrides.
lens_settings lens_flare_resolve_settings(int lens_idx, const lens_overrides& overrides);

// The iris and starburst textures for a lens, from a cache of one iris. Returns nullptr for an
// invalid index. A different lens with an equal iris keeps the cached textures.
const lens_flare_textures* lens_flare_get_textures(int lens_idx);

// Make the textures of the mounted lens now, so that the first frame with a flare does not
// have to. Call this after a lens is mounted for a scene that will be rendered. Without
// post-processing the textures are not used, so do not call it for such a scene.
void lens_flare_prime_textures();

// Increases with each rebuild of the cached textures.
unsigned int lens_flare_get_texture_generation();

// For a render backend: returns the textures to upload, or nullptr when the uploaded copy is
// current. `cached_generation` is the generation of that copy, 0 = none. A non-null return updates it.
const lens_flare_textures* lens_flare_textures_if_changed(int lens_idx, unsigned int& cached_generation);

// Go back to $Default Lens: and remove all changes that the lab made. Called from
// stars_pre_level_init().
void lens_flare_reset_for_level();

// Settings that no lens and no mission has. Only the lab changes them, and
// lens_flare_reset_for_level() restores the defaults.
struct lens_flare_tuning {
	// The maximum brightness of the flare in HDR output, as a multiple of paper white. It
	// does not change SDR output.
	float hdr_headroom = 2.5f;

	// Whether a thruster flare draws ghosts. Off by default, because a frame can have dozens
	// of nozzles, and their ghosts are expensive and look like noise.
	bool thruster_ghosts = false;
};

lens_flare_tuning& lens_flare_get_tuning();

// ---- the camera lens ----
//
// There is one lens for all light sources. It comes from "$Default Lens:", and the lab can
// change it.

// The names that are used instead of a lens name
#define LENS_NAME_NONE    "<none>"
#define LENS_NAME_DEFAULT "<default>"

// Mount a lens:
//
//   "" or nullptr   the table default
//   <default>       the table default
//   <none>          no lens, also when the table has a default
//   a lens name     that lens
//
// An unknown name gives the table default. Then the function returns false, and it shows a
// warning if `warn` is true.
bool lens_flare_switch_to(const char* lens_name, bool warn = true);

// The lens in use (a lab lens has priority over the lens of the mission), -1 = none.
int lens_flare_active_lens();

// Name of the lens of the mission. This ignores a lab lens.
const char* lens_flare_mission_lens_name();

// Lab override of the camera lens. Unset = the lens of the mission, -1 = no lens.
void lens_flare_set_lab_lens(int lens_idx);
void lens_flare_clear_lab_lens();
std::optional<int> lens_flare_get_lab_lens();

// How much of the sprite sun and its glow the drawn starburst replaces, from 0 to 1. It is 0
// when the flare pass draws no starburst for this sun, or when the settings keep the sun bitmap. The
// sun renderer multiplies the sprites by 1 minus this value, so that the two do not add up.
float lens_flare_sun_starburst_coverage(int sun_n);

// True when the flare pass can flare this sun in the current scene render. Only then the
// legacy $Flare: sprites are not drawn.
bool lens_flare_pass_covers_sun(int sun_n);

enum class flare_source_kind {
	sun,
	thruster,
	beam,
};

// The part of the render target that the scene occupies, as fractions of its size, with the
// origin at the top left. It is not the full target when the scene has a clip rectangle.
struct lens_flare_viewport {
	float x = 0.0f;
	float y = 0.0f;
	float w = 1.0f;
	float h = 1.0f;
};

// The quads of one light source. All sources use the textures of the mounted lens.
struct lens_flare_draw {
	int instances = 0; // quads to draw
	// Uniform block of this draw, valid until the next lens_flare_frame_update()
	const generic_data::lens_flare_data* data = nullptr;

	// Diagnostics for the lab
	flare_source_kind kind = flare_source_kind::sun;
	int source_index = -1;     // sun index, or objnum of the ship or the beam
	float visibility = 0.0f;   // the fade that is already part of the tint
	float off_axis_deg = 0.0f; // paraxial field angle of the source
	float output_scale = 1.0f; // SDR/HDR multiplier of this frame
};

// Find what the flare pass draws in this scene render, and publish it. stars_draw() calls this
// after the view and projection matrices are set, and before the sun sprites are drawn.
void lens_flare_frame_update();

// Publish an empty frame, for a scene render without a flare pass, for example an environment map.
void lens_flare_clear_frame();

// The draws from the last lens_flare_frame_update(): suns, then thrusters, then beams. The
// render backends draw exactly these, into lens_flare_get_frame_viewport().
const SCP_vector<lens_flare_draw>& lens_flare_get_frame_draws();
const lens_flare_viewport& lens_flare_get_frame_viewport();

// ---- thruster flares ----

// "$Thruster Flare:" of a species in species_defs.tbl. Each lit nozzle is one source.
struct thruster_flare_info {
	// The block in the table sets this. Without it, the engines of a species do not flare.
	bool enabled = false;

	// Brightness of a nozzle of radius r at a distance of 32r. It scales with the apparent size.
	// The values are large because a nozzle at combat range looks much smaller than that. The
	// afterburner value replaces the normal value.
	float intensity = 6.0f;
	float afterburner_intensity = 15.0f;

	vec3d color = {{{1.0f, 1.0f, 1.0f}}}; // linear rgb
};

// The lab override of the settings of all species. lens_flare_reset_for_level() clears it.
std::optional<thruster_flare_info>& lens_flare_lab_thruster_flare();

// The settings in force for a species. An unknown species gets the defaults, thus "off".
thruster_flare_info lens_flare_thruster_settings(int species_idx);

// ---- internals exposed for unit testing ----

// The lens that "$Default Lens:" names, or "" without a default.
const char* lens_flare_default_name();

// The coverage of lens_flare_sun_starburst_coverage() for a sun with this intensity. The intensity
// includes the occlusion.
float lens_flare_starburst_coverage(const lens_system& lens, const lens_settings& set, float source_intensity);

// Find the ghosts of a lens. Returns false (without ghosts) if the prescription is unusable.
bool lens_flare_precompute(lens_system& lens);

// Normal-incidence reflectance of an interface n1 -> n2 at lambda_nm, with a quarter-wave AR
// coating tuned to lambda0_nm (0 = uncoated). The coating index is max(1.38, sqrt(n1*n2)).
float lens_flare_fresnel_reflectance(float n1, float n2, float lambda0_nm, float lambda_nm);

// In-place radix-2 2D FFT of a size x size complex grid. The size must be a power of two.
void lens_flare_fft2d(SCP_vector<std::complex<float>>& data, int size, bool inverse);

// Render only the iris mask, without the starburst.
void lens_flare_generate_aperture_mask(const lens_aperture& ap, lens_flare_textures* out);

} // namespace graphics
