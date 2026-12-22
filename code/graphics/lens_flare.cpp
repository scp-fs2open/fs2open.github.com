#include "lens_flare.h"
#include "lens_flare_internal.h"

#include "globalincs/systemvars.h"
#include "globalincs/utility.h"

#include "graphics/2d.h"
#include "graphics/openxr.h"
#include "graphics/util/uniform_structs.h"
#include "io/timer.h"
#include "lighting/lighting.h"
#include "lighting/lighting_profiles.h"
#include "math/floating.h"
#include "mission/missionparse.h"
#include "object/object.h"
#include "render/3d.h"
#include "ship/shipfx.h"
#include "starfield/starfield.h"
#include "starfield/supernova.h"

#include <algorithm>
#include <cmath>

extern int Game_subspace_effect;

namespace graphics {
namespace {

lens_flare_tuning Tuning;
lens_overrides Overrides;
lens_strength_factors Strength_factors;

// The lowest usable hdr_headroom. It prevents a division by zero.
constexpr float MIN_HDR_HEADROOM = 0.01f;

// Limit of the (entrance pupil / ghost size)^2 energy concentration of an almost focused ghost
constexpr float GHOST_ENERGY_CAP = 400.0f;

// The minimum half-extent of a ghost, as a fraction of the sensor width. It prevents that an almost
// focused ghost becomes a point.
constexpr float GHOST_MIN_HALFEXT = 0.004f;

// Without the starburst and streak slots, see pack_source_instances()
static_assert(MAX_LENS_FLARE_GHOSTS == generic_data::MAX_LENS_FLARE_INSTANCES - 2,
	"MAX_LENS_FLARE_GHOSTS no longer matches the uniform block's instance budget");

SCP_vector<lens_system> Lens_systems;

// The textures, and the iris that they were made from. lens_idx is the lens that this iris
// was last resolved for.
struct texture_cache {
	int lens_idx = -1;
	lens_aperture aperture;
	std::unique_ptr<lens_flare_textures> textures;
};
texture_cache Tex_cache;

// 0 means "nothing uploaded" to the render backends
unsigned int Texture_generation = 1;

// Minimum time between two rebuilds for iris edits, in ms
constexpr int APERTURE_REGEN_INTERVAL = 100;
bool Aperture_dirty = false;
UI_TIMESTAMP Aperture_dirty_stamp;

// Occlusion visibility of each sun, smoothed over frames
SCP_vector<float> Sun_visibility;
UI_TIMESTAMP Sun_visibility_stamp;

// The default can be named before the lens is defined, so it stays a name until all tables are read
SCP_string Default_lens_name;
int Default_lens = -1;
int Mission_lens = -1;
std::optional<int> Lab_lens;

// The draws point into Frame_data
SCP_vector<generic_data::lens_flare_data> Frame_data;
SCP_vector<lens_flare_draw> Frame_draws;

lens_flare_viewport Frame_viewport;

// Indexed by sun, see lens_flare_sun_starburst_coverage()
SCP_vector<float> Sun_starburst_coverage;

// The lens in the last "rendering through lens" log line
int Logged_lens = -2;

// Whether the flare pass can draw in this scene render, for any source
bool pass_globally_possible()
{
	if (Lens_systems.empty() || !gr_is_capable(gr_capability::CAPABILITY_LENS_FLARE)) {
		return false;
	}
	// Both backends set this only between scene_texture_begin() and scene_texture_end(), and only
	// with post-processing. Without it, no flare pass comes after this render.
	if (!High_dynamic_range) {
		return false;
	}
	if (gr_screen.rendering_to_texture != -1) {
		// OpenGL draws such a scene upside down, and Vulkan has no flare pass there
		return false;
	}
	if (Game_subspace_effect) {
		return false;
	}
	if (openxr_enabled()) {
		// A per-eye camera-lens artifact is wrong in VR
		return false;
	}
	// same conditions under which the sun sprites themselves are drawn
	if (The_mission.flags[Mission::Mission_Flags::Fullneb] || !Detail.planets_suns) {
		return false;
	}
	return true;
}

// How visible a sun is to the flare, in 0..1: the occlusion, smoothed over some frames, times a
// fade near the edge of the view. `dot` is the sun direction against the view axis. `snap`
// skips the smoothing.
float sun_visibility(int sun_n, const vec3d& sun_dir, float dot, float dt, bool snap)
{
	if (sz2i(Sun_visibility.size()) <= sun_n) {
		Sun_visibility.resize(sun_n + 1, 0.0f);
	}

	// This runs at the start of stars_draw(), before stars_draw_sun() adds the sun lights of this frame.
	// The light list is empty here, so the test uses the sun direction and not the light.
	// Viewer_obj is null in each exterior view, so only a ship that contains the eye is excluded.
	bool occluded = (dot <= 0.0f) || shipfx_eye_in_shadow_dir(&Eye_position, Viewer_obj, &sun_dir);

	float target = occluded ? 0.0f : 1.0f;
	float& vis = Sun_visibility[sun_n];
	if (snap) {
		vis = target;
	} else {
		vis += (target - vis) * MIN(dt * 8.0f, 1.0f);
	}

	float axis_fade = std::clamp((dot - 0.2f) / 0.3f, 0.0f, 1.0f);
	return vis * axis_fade;
}

// The sensor half-extents of the lens, and the size of the scene rectangle that it maps to
struct film_gate {
	float clip_w = 0.0f, clip_h = 0.0f; // pixels
	float half_w = 0.0f, half_h = 0.0f; // mm
};

// Where a light source's image lands on the film.
struct film_image {
	float dist_mm = 0.0f;               // distance from the sensor centre
	float theta = 0.0f;                 // matching paraxial field angle
	float axis_x = 1.0f, axis_y = 0.0f; // unit direction the flare is strung along
};

// Project a source onto the film gate. Returns false when the source is not on the sensor side.
bool project_source(const flare_source& src, const film_gate& gate, float efl, film_image* out)
{
	vertex vex;
	memset(&vex, 0, sizeof(vertex));
	g3_rotate_faraway_vertex(&vex, &src.pos);

	if (vex.codes & CC_BEHIND) {
		return false;
	}
	if (!(vex.flags & PF_PROJECTED)) {
		g3_project_vertex(&vex);
	}
	if (vex.flags & PF_OVERFLOW) {
		return false;
	}

	float sx = vex.screen.xyw.x / gate.clip_w * 2.0f - 1.0f;
	float sy = 1.0f - vex.screen.xyw.y / gate.clip_h * 2.0f;

	float smx = sx * gate.half_w;
	float smy = sy * gate.half_h;

	out->dist_mm = sqrtf(smx * smx + smy * smy);
	out->theta = out->dist_mm / efl;
	out->axis_x = 1.0f;
	out->axis_y = 0.0f;
	if (out->dist_mm > 1e-4f) {
		out->axis_x = smx / out->dist_mm;
		out->axis_y = smy / out->dist_mm;
	}
	return true;
}

} // namespace

const std::array<lens_mission_field<lens_aperture>, 19> Lens_aperture_mission_fields = {{
	{"+Rotation:", [](lens_aperture& ap) -> float& { return ap.rotation; }},
	{"+Curvature:", [](lens_aperture& ap) -> float& { return ap.curvature; }},
	{"+Softness:", [](lens_aperture& ap) -> float& { return ap.softness; }},
	{"+Grating Strength:", [](lens_aperture& ap) -> float& { return ap.grating.strength; }},
	{"+Grating Density:", [](lens_aperture& ap) -> float& { return ap.grating.density; }},
	{"+Grating Length:", [](lens_aperture& ap) -> float& { return ap.grating.length; }},
	{"+Grating Width:", [](lens_aperture& ap) -> float& { return ap.grating.width; }},
	{"+Grating Softness:", [](lens_aperture& ap) -> float& { return ap.grating.softness; }},
	{"+Scratches Strength:", [](lens_aperture& ap) -> float& { return ap.scratches.strength; }},
	{"+Scratches Density:", [](lens_aperture& ap) -> float& { return ap.scratches.density; }},
	{"+Scratches Length:", [](lens_aperture& ap) -> float& { return ap.scratches.length; }},
	{"+Scratches Width:", [](lens_aperture& ap) -> float& { return ap.scratches.width; }},
	{"+Scratches Rotation:", [](lens_aperture& ap) -> float& { return ap.scratches.rotation; }},
	{"+Scratches Rotation Variation:", [](lens_aperture& ap) -> float& { return ap.scratches.rotation_variation; }},
	{"+Scratches Softness:", [](lens_aperture& ap) -> float& { return ap.scratches.softness; }},
	{"+Dust Strength:", [](lens_aperture& ap) -> float& { return ap.dust.strength; }},
	{"+Dust Density:", [](lens_aperture& ap) -> float& { return ap.dust.density; }},
	{"+Dust Radius:", [](lens_aperture& ap) -> float& { return ap.dust.radius; }},
	{"+Dust Softness:", [](lens_aperture& ap) -> float& { return ap.dust.softness; }},
}};

const std::array<lens_mission_field<lens_anamorphic>, 4> Lens_anamorphic_mission_fields = {{
	{"+Squeeze:", [](lens_anamorphic& an) -> float& { return an.squeeze; }},
	{"+Streak Strength:", [](lens_anamorphic& an) -> float& { return an.streak.strength; }},
	{"+Streak Length:", [](lens_anamorphic& an) -> float& { return an.streak.length; }},
	{"+Streak Thickness:", [](lens_anamorphic& an) -> float& { return an.streak.thickness; }},
}};

lens_overrides& lens_flare_overrides() { return Overrides; }

lens_strength_factors& lens_flare_strength_factors() { return Strength_factors; }

lens_settings lens_flare_effective_settings(int lens_idx)
{
	lens_settings s = lens_flare_resolve_settings(lens_idx, Overrides);
	s.intensity *= Strength_factors.intensity;
	s.ghost_brightness *= Strength_factors.ghost_brightness;
	s.starburst_brightness *= Strength_factors.starburst_brightness;
	s.starburst_scale *= Strength_factors.starburst_scale;
	return s;
}

lens_settings lens_flare_resolve_settings(int lens_idx, const lens_overrides& overrides)
{
	lens_settings s;
	if (const lens_system* lens = lens_flare_get_system(lens_idx)) {
		s.aperture = lens->aperture;
		s.anamorphic = lens->anamorphic;
		s.intensity = lens->intensity;
		s.starburst = lens->starburst;
		s.starburst_scale = lens->starburst_scale;
		s.keep_sun_bitmap = lens->keep_sun_bitmap;
		s.max_ghosts = lens->max_ghosts;
	}

	if (overrides.aperture)
		s.aperture = *overrides.aperture;
	if (overrides.anamorphic)
		s.anamorphic = *overrides.anamorphic;
	if (overrides.intensity)
		s.intensity = *overrides.intensity;
	if (overrides.starburst)
		s.starburst = *overrides.starburst;
	if (overrides.starburst_scale)
		s.starburst_scale = *overrides.starburst_scale;
	if (overrides.keep_sun_bitmap)
		s.keep_sun_bitmap = *overrides.keep_sun_bitmap;
	if (overrides.max_ghosts)
		s.max_ghosts = *overrides.max_ghosts;
	if (overrides.ghost_brightness)
		s.ghost_brightness = *overrides.ghost_brightness;
	if (overrides.starburst_brightness)
		s.starburst_brightness = *overrides.starburst_brightness;

	return s;
}

namespace {

const lens_aperture& effective_aperture(int lens_idx)
{
	if (Overrides.aperture) {
		return *Overrides.aperture;
	}
	static const lens_aperture Fallback;
	const lens_system* lens = lens_flare_get_system(lens_idx);
	return (lens != nullptr) ? lens->aperture : Fallback;
}

void drop_texture_cache()
{
	Tex_cache.textures.reset();
	Tex_cache.lens_idx = -1;
	Texture_generation++;
}

// Apply a scheduled iris edit, at most one time in each APERTURE_REGEN_INTERVAL. A slider drag
// edits the iris in each frame, and a rebuild is too slow for that. An edit of the iris must not
// cause a rebuild anywhere else.
void flush_pending_aperture_edit()
{
	if (!Aperture_dirty) {
		return;
	}
	if (Aperture_dirty_stamp.isValid() && !ui_timestamp_elapsed(Aperture_dirty_stamp)) {
		return;
	}
	Aperture_dirty = false;
	Aperture_dirty_stamp = ui_timestamp(APERTURE_REGEN_INTERVAL);

	// Without a lens index, lens_flare_get_textures() compares the iris
	if (Tex_cache.lens_idx < 0 || Tex_cache.aperture == effective_aperture(Tex_cache.lens_idx)) {
		return;
	}
	drop_texture_cache();
}

} // namespace

void lens_flare_overrides_changed()
{
	Aperture_dirty = true;

	flush_pending_aperture_edit();
}

void lens_flare_init()
{
	lens_flare_close();

	lens_flare_parse_tables(Lens_systems, Default_lens_name);

	if (!Default_lens_name.empty()) {
		Default_lens = lens_flare_lookup(Default_lens_name.c_str());
		if (Default_lens < 0) {
			Warning(LOCATION, "$Default Lens: names '%s', which no lens table defines.", Default_lens_name.c_str());
		}
	}
	Mission_lens = Default_lens;

	mprintf(("Lens flares: %d lens system(s) loaded, default lens '%s'\n", sz2i(Lens_systems.size()),
		lens_flare_default_name()));
}

void lens_flare_close()
{
	Lens_systems.clear();
	Default_lens_name.clear();
	Default_lens = -1;
	Frame_data.clear();
	lens_flare_reset_for_level();
	drop_texture_cache();
}

int lens_flare_lookup(const char* name)
{
	return find_item_with_string(Lens_systems, &lens_system::name, name);
}

int lens_flare_num_systems()
{
	return sz2i(Lens_systems.size());
}

const lens_system* lens_flare_get_system(int lens_idx)
{
	if (!SCP_vector_inbounds(Lens_systems, lens_idx)) {
		return nullptr;
	}
	return &Lens_systems[lens_idx];
}

lens_flare_tuning& lens_flare_get_tuning() { return Tuning; }

const char* lens_flare_default_name()
{
	return SCP_vector_inbounds(Lens_systems, Default_lens) ? Lens_systems[Default_lens].name.c_str() : "";
}

bool lens_flare_switch_to(const char* lens_name, bool warn)
{
	if (lens_name == nullptr || *lens_name == '\0' || !stricmp(lens_name, LENS_NAME_DEFAULT)) {
		Mission_lens = Default_lens;
		return true;
	}
	if (!stricmp(lens_name, LENS_NAME_NONE)) {
		Mission_lens = -1;
		return true;
	}

	Mission_lens = lens_flare_lookup(lens_name);
	if (Mission_lens >= 0) {
		return true;
	}

	Mission_lens = Default_lens;
	if (warn) {
		Warning(LOCATION, "No lens system named '%s' is defined in lens_flares.tbl; using the default lens.",
			lens_name);
	}
	return false;
}

int lens_flare_active_lens()
{
	int lens_idx = Lab_lens.value_or(Mission_lens);
	return SCP_vector_inbounds(Lens_systems, lens_idx) ? lens_idx : -1;
}

const char* lens_flare_mission_lens_name()
{
	return SCP_vector_inbounds(Lens_systems, Mission_lens) ? Lens_systems[Mission_lens].name.c_str() : "";
}

void lens_flare_set_lab_lens(int lens_idx)
{
	Lab_lens = lens_idx;
}

void lens_flare_clear_lab_lens()
{
	Lab_lens.reset();
}

std::optional<int> lens_flare_get_lab_lens()
{
	return Lab_lens;
}

const SCP_vector<lens_flare_draw>& lens_flare_get_frame_draws()
{
	return Frame_draws;
}

const lens_flare_viewport& lens_flare_get_frame_viewport() { return Frame_viewport; }

float lens_flare_sun_starburst_coverage(int sun_n)
{
	return SCP_vector_inbounds(Sun_starburst_coverage, sun_n) ? Sun_starburst_coverage[sun_n] : 0.0f;
}

bool lens_flare_pass_covers_sun(int sun_n)
{
	return lens_flare_active_lens() >= 0 && pass_globally_possible() && stars_sun_has_camera_lens_flare(sun_n);
}

const lens_flare_textures* lens_flare_get_textures(int lens_idx)
{
	if (!SCP_vector_inbounds(Lens_systems, lens_idx)) {
		return nullptr;
	}

	// flush_pending_aperture_edit() handles an edit of the iris of the same lens
	const bool lens_changed = Tex_cache.lens_idx != lens_idx;
	Tex_cache.lens_idx = lens_idx;
	if (Tex_cache.textures == nullptr || (lens_changed && Tex_cache.aperture != effective_aperture(lens_idx))) {
		Tex_cache.aperture = effective_aperture(lens_idx);
		Tex_cache.textures = std::make_unique<lens_flare_textures>();
		lens_flare_generate_textures(Tex_cache.aperture, Tex_cache.textures.get());
		Texture_generation++;
	}
	return Tex_cache.textures.get();
}

const lens_flare_textures* lens_flare_textures_if_changed(int lens_idx, unsigned int& cached_generation)
{
	// This can change Texture_generation
	const lens_flare_textures* tex = lens_flare_get_textures(lens_idx);
	if (tex == nullptr || cached_generation == Texture_generation) {
		return nullptr;
	}
	cached_generation = Texture_generation;
	return tex;
}

void lens_flare_prime_textures()
{
	if (gr_is_capable(gr_capability::CAPABILITY_LENS_FLARE)) {
		lens_flare_get_textures(lens_flare_active_lens());
	}
}

void lens_flare_reset_for_level()
{
	Mission_lens = Default_lens;
	lens_flare_clear_lab_lens();
	Overrides.clear();
	Strength_factors = lens_strength_factors();
	Tuning = lens_flare_tuning();
	Logged_lens = -2;

	// Keep the textures. lens_flare_get_textures() makes new ones if the next iris is different.
	Tex_cache.lens_idx = -1;
	lens_flare_clear_frame();
	Sun_visibility.clear();
	Sun_visibility_stamp = UI_TIMESTAMP::invalid();

	// A stamp that stays valid would delay the first iris edit of the next mission
	Aperture_dirty = false;
	Aperture_dirty_stamp = UI_TIMESTAMP::invalid();
}

unsigned int lens_flare_get_texture_generation() { return Texture_generation; }

bool lens_flare_aperture_edit_pending() { return Aperture_dirty; }

namespace {

// Each emit_* function writes one kind of quad. See lens_flare_instance_data for the meaning of
// the fields. Read the prescription from the lens, and everything that a mission can override
// from the settings.

void instance_init(generic_data::lens_flare_instance_data& inst, float kind)
{
	inst = {};
	inst.center.xyzw.w = kind;
}

void emit_ghost(generic_data::lens_flare_instance_data& inst, const lens_system& lens, const lens_settings& set,
	const lens_flare_ghost& ghost, float theta)
{
	instance_init(inst, generic_data::LENS_QUAD_GHOST);

	const float pupil = lens.entrance_radius;
	const float min_halfext = lens.sensor_width * GHOST_MIN_HALFEXT;

	for (int k = 0; k < 3; k++) {
		// Full path matrix F = Ms * Ma; only row 0 (heights) is needed
		float f_a = ghost.ms[k][0] * ghost.ma[k][0] + ghost.ms[k][1] * ghost.ma[k][2];
		float f_b = ghost.ms[k][0] * ghost.ma[k][1] + ghost.ms[k][1] * ghost.ma[k][3];

		float halfext = MAX(fabsf(f_a) * pupil, min_halfext);
		float energy = MIN((pupil * pupil) / (halfext * halfext), GHOST_ENERGY_CAP);

		inst.center.a1d[k] = f_b * theta;
		inst.halfext.a1d[k] = halfext;
		inst.apscale.a1d[k] = ghost.ma[k][0] * pupil / lens.aperture_radius;
		inst.apoff.a1d[k] = ghost.ma[k][1] * theta / lens.aperture_radius;
		inst.color.a1d[k] = ghost.reflectance[k] * energy * MAX(set.ghost_brightness, 0.0f);
	}
}

// `sdist` is the distance of the image of the source from the sensor centre
void emit_starburst(generic_data::lens_flare_instance_data& inst, const lens_system& lens, const lens_settings& set,
	float sdist)
{
	instance_init(inst, generic_data::LENS_QUAD_STARBURST);

	const float halfext = MAX(set.starburst_scale, 0.0f) * lens.sensor_width * 0.12f;

	// The tabled $Intensity: calibrates the ghosts for the glass and the coating of the lens. The
	// starburst depends on neither, so remove that calibration here. An intensity from a sexp or
	// a mission still scales the starburst.
	const float calibration = (lens.intensity > 0.0f) ? LENS_DEFAULT_INTENSITY / lens.intensity : 1.0f;

	for (int k = 0; k < 3; k++) {
		inst.center.a1d[k] = sdist;
		inst.halfext.a1d[k] = halfext;
		inst.color.a1d[k] = MAX(set.starburst_brightness, 0.0f) * calibration;
	}
}

// The brightness of the drawn starburst relative to the calibrated default, from 0 to 1.
// source_intensity includes the occlusion. The product is clamped one time, so a strong
// starburst setting can compensate for a dim sun.
float starburst_coverage(const lens_system& lens, const lens_settings& set, float source_intensity)
{
	if (set.keep_sun_bitmap || !set.starburst || set.starburst_scale <= 0.0f) {
		return 0.0f;
	}
	const float tabled_intensity = (lens.intensity > 0.0f) ? lens.intensity : LENS_DEFAULT_INTENSITY;
	const float brightness = MAX(set.starburst_brightness, 0.0f) / lens_settings().starburst_brightness;
	const float intensity = MAX(set.intensity, 0.0f) / tabled_intensity;
	return std::clamp(brightness * intensity * MAX(source_intensity, 0.0f), 0.0f, 1.0f);
}

// The streak uses halfext as a half-length and a half-thickness
void emit_streak(generic_data::lens_flare_instance_data& inst, const lens_system& lens, const lens_settings& set,
	float sdist)
{
	instance_init(inst, generic_data::LENS_QUAD_STREAK);

	const lens_streak& streak = set.anamorphic.streak;
	const float min_halfext = lens.sensor_width * GHOST_MIN_HALFEXT;
	const float half_len = MAX(streak.length * lens.sensor_width * 0.5f, min_halfext);

	inst.center.xyzw.x = sdist;
	inst.halfext.xyzw.x = half_len;
	inst.halfext.xyzw.y = MAX(half_len * streak.thickness, min_halfext * 0.25f);

	// The shader multiplies this by the colour of the source
	for (int k = 0; k < 3; k++) {
		inst.color.a1d[k] = streak.tint[k] * streak.strength;
	}
}

// Write the quads of one source into a uniform block and return their number. `sdist` is the
// distance of its image from the sensor centre in mm, `theta` its paraxial field angle.
int pack_source_instances(const lens_system& lens, const lens_settings& set, float theta, float sdist,
	generic_data::lens_flare_data* out)
{
	// The starburst and the streak reserve their slots, so the ghosts cannot use them
	const bool wants_starburst = set.starburst;
	const bool wants_streak = set.anamorphic.streak.strength > 0.0f;

	const int reserved = (wants_starburst ? 1 : 0) + (wants_streak ? 1 : 0);
	// lens.ghosts is in order of brightness
	const int ghost_budget =
		MIN(generic_data::MAX_LENS_FLARE_INSTANCES - reserved, MAX(set.max_ghosts, 0));

	int count = 0;
	for (const auto& ghost : lens.ghosts) {
		if (count >= ghost_budget) {
			break;
		}
		emit_ghost(out->instances[count++], lens, set, ghost, theta);
	}
	if (wants_starburst) {
		emit_starburst(out->instances[count++], lens, set, sdist);
	}
	if (wants_streak) {
		emit_streak(out->instances[count++], lens, set, sdist);
	}
	Assertion(count <= generic_data::MAX_LENS_FLARE_INSTANCES,
		"Lens flare packed %d instances into %d slots -- the ghost budget no longer reserves the "
		"starburst/streak slots correctly",
		count, generic_data::MAX_LENS_FLARE_INSTANCES);

	out->n_instances = count;
	// The shader divides by this
	out->squeeze = MAX(set.anamorphic.squeeze, 0.01f);
	out->pad[0] = out->pad[1] = 0.0f;
	return count;
}

} // namespace

void lens_flare_clear_frame()
{
	Frame_draws.clear();
	Sun_starburst_coverage.clear();
}

namespace {

void gather_sun_sources(SCP_vector<flare_source>& out, float dt, bool snap)
{
	const int num_suns = stars_get_num_suns();

	for (int sun_n = 0; sun_n < num_suns; sun_n++) {
		const auto sun_light = stars_get_sun_rgbi(sun_n);
		if (!sun_light) {
			continue;
		}

		// The lens must not add a flare to a sun that is tabled without one
		if (!stars_sun_has_camera_lens_flare(sun_n)) {
			continue;
		}

		vec3d sun_pos = vmd_zero_vector;
		sun_pos.xyz.y = 1.0f;
		stars_get_sun_pos(sun_n, &sun_pos);
		vec3d sun_dir = sun_pos;
		vm_vec_normalize(&sun_dir);

		float dot = vm_vec_dot(&sun_dir, &Eye_matrix.vec.fvec);

		float total_vis = sun_visibility(sun_n, sun_dir, dot, dt, snap);
		if (total_vis < 0.005f) {
			continue;
		}

		flare_source src;
		src.pos = sun_pos;
		src.color = sun_light->color;
		src.intensity = sun_light->intensity * total_vis;
		src.visibility = total_vis;
		src.index = sun_n;
		out.push_back(src);
	}
}

} // namespace

void lens_flare_frame_update(bool draw_suns)
{
	lens_flare_clear_frame();

	flush_pending_aperture_edit();

	const int lens_idx = lens_flare_active_lens();
	if (lens_idx < 0 || !pass_globally_possible()) {
		return;
	}
	const lens_system& lens = Lens_systems[lens_idx];

	const lens_settings settings = lens_flare_effective_settings(lens_idx);

	film_gate gate;
	gate.clip_w = i2fl(gr_screen.clip_width);
	gate.clip_h = i2fl(gr_screen.clip_height);
	if (gate.clip_w <= 0.0f || gate.clip_h <= 0.0f) {
		return;
	}
	// The clip can change before the flare pass runs, so publish it here
	Frame_viewport.x = i2fl(gr_screen.offset_x) / i2fl(gr_screen.max_w);
	Frame_viewport.y = i2fl(gr_screen.offset_y) / i2fl(gr_screen.max_h);
	Frame_viewport.w = gate.clip_w / i2fl(gr_screen.max_w);
	Frame_viewport.h = gate.clip_h / i2fl(gr_screen.max_h);
	gate.half_w = lens.sensor_width * 0.5f;
	gate.half_h = gate.half_w * gate.clip_h / gate.clip_w;

	// Frame time for visibility smoothing (snap if we haven't run for a while)
	float dt = 0.25f;
	if (Sun_visibility_stamp.isValid()) {
		dt = ui_timestamp_since(Sun_visibility_stamp) * 0.001f;
	}
	Sun_visibility_stamp = ui_timestamp();
	bool snap = (dt > 1.0f) || (dt < 0.0f);

	static SCP_vector<flare_source> sources;
	sources.clear();
	if (draw_suns) {
		gather_sun_sources(sources, dt, snap);
	}
	if (sources.empty()) {
		return;
	}

	// The loop keeps pointers into this, so it must not grow there
	if (Frame_data.size() < sources.size()) {
		Frame_data.resize(sources.size());
	}
	Sun_starburst_coverage.resize(stars_get_num_suns(), 0.0f);

	// The SDR tone curve compresses the bright parts of the flare, but HDR output does not. Thus the
	// shader limits the flare in HDR. Do not scale the whole flare here: the scene gets no such scale,
	// so the faint ghosts would lose their contrast.
	const float hdr_compression = Gr_hdr_output_active
		? lighting_profiles::current_exposure() / MAX(Tuning.hdr_headroom, MIN_HDR_HEADROOM)
		: 0.0f;

	for (const auto& src : sources) {
		film_image image;
		if (!project_source(src, gate, lens.efl, &image)) {
			continue;
		}

		// The push_back below commits the slot
		generic_data::lens_flare_data* out = &Frame_data[Frame_draws.size()];

		out->axis.x = image.axis_x;
		out->axis.y = image.axis_y;
		out->ndc_scale.x = 1.0f / gate.half_w;
		out->ndc_scale.y = 1.0f / gate.half_h;
		const float tint_scale = src.intensity * MAX(settings.intensity, 0.0f);
		out->tint.xyzw.x = src.color.xyz.x * tint_scale;
		out->tint.xyzw.y = src.color.xyz.y * tint_scale;
		out->tint.xyzw.z = src.color.xyz.z * tint_scale;
		out->tint.xyzw.w = hdr_compression;

		int count = pack_source_instances(lens, settings, image.theta, image.dist_mm, out);
		if (count == 0) {
			continue;
		}

		lens_flare_draw draw;
		draw.source_index = src.index;
		draw.instances = count;
		draw.data = out;
		draw.visibility = src.visibility;
		draw.off_axis_deg = fl_degrees(image.theta);
		Frame_draws.push_back(draw);

		// The sprite of the first sun grows during a supernova, and the starburst does not. Thus the
		// starburst cannot replace that sprite.
		if (!supernova_active() || src.index != 0) {
			Sun_starburst_coverage[src.index] = starburst_coverage(lens, settings, src.intensity);
		}
	}

	if (!Frame_draws.empty() && lens_idx != Logged_lens) {
		Logged_lens = lens_idx;
		mprintf(("Lens flare: rendering through lens '%s' (%d ghosts + %s)\n", lens.name.c_str(),
			MIN(sz2i(lens.ghosts.size()), MAX(settings.max_ghosts, 0)),
			settings.starburst ? "starburst" : "no starburst"));
	}
}

} // namespace graphics
