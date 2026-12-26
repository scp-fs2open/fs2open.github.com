#include "lens_flare.h"
#include "lens_flare_internal.h"

#include "globalincs/systemvars.h"

#include "model/model.h"
#include "object/object.h"
#include "render/3d.h"
#include "ship/ship.h"
#include "species_defs/species_defs.h"

#include <algorithm>
#include <optional>

// Engine nozzles as lens-flare sources. Each lit nozzle is one source, because the engine banks
// of a capital ship are too far apart to share one flare.

namespace graphics {
namespace {

std::optional<thruster_flare_info> Lab_thruster_flare;

// A source below this cannot change a pixel. Keep it much lower than what is visible, because
// the budget selects the flares and not this threshold.
constexpr float MIN_SOURCE_INTENSITY = 0.002f;

// Append one source for each lit nozzle of this ship that faces the camera.
void gather_ship_nozzles(object* objp, SCP_vector<flare_source>& out)
{
	const ship* shipp = &Ships[objp->instance];
	const ship_info* sip = &Ship_info[shipp->ship_info_index];

	const thruster_flare_info flare = lens_flare_thruster_settings(sip->species);
	if (!flare.enabled || sip->model_num < 0) {
		return;
	}
	const polymodel* pm = model_get(sip->model_num);
	if (pm == nullptr || pm->n_thrusters <= 0) {
		return;
	}

	if (!(objp->flags[Object::Object_Flags::Renders]) || !ship_thruster_glow_is_drawn(objp)) {
		return;
	}
	// In a cockpit view, the engines are behind the camera
	if (objp == Viewer_obj && viewer_mode_is_cockpit()) {
		return;
	}

	// model_render_params::set_thruster_info() clamps the thrust in the same way, so the flare
	// follows the size of the glow
	const float throttle = std::clamp(objp->phys_info.linear_thrust.xyz.z, 0.1f, 1.0f);
	const bool use_ab = (objp->phys_info.flags & (PF_AFTERBURNER_ON | PF_BOOSTER_ON)) != 0;

	const bool draw_ghosts = lens_flare_get_tuning().thruster_ghosts;
	const float brightness = use_ab ? flare.afterburner_intensity : flare.intensity;

	for (int i = 0; i < pm->n_thrusters; i++) {
		const thruster_bank& bank = pm->thrusters[i];
		if (!bank.points || !model_should_render_engine_glow(OBJ_INDEX(objp), bank.obj_num)) {
			continue;
		}

		for (int j = 0; j < bank.num_points; j++) {
			const glow_point& gpt = bank.points[j];
			vec3d world_pnt, model_norm, world_norm;
			if (!model_get_thruster_glow_point(pm, &bank, &gpt, shipp, &objp->orient, &objp->pos, &world_pnt,
					&model_norm)) {
				continue;
			}
			vm_vec_unrotate(&world_norm, &model_norm, &objp->orient);

			float apparent;
			if (!lens_flare_nozzle_apparent(world_pnt, world_norm, gpt.radius, Eye_position, &apparent)) {
				continue;
			}

			flare_source src;
			src.pos = world_pnt;
			src.color = flare.color;
			src.intensity = brightness * throttle * lens_flare_apparent_ratio(apparent);
			src.draw_ghosts = draw_ghosts;
			src.visibility = throttle;
			src.kind = flare_source_kind::thruster;
			src.index = OBJ_INDEX(objp);

			if (src.intensity >= MIN_SOURCE_INTENSITY) {
				out.push_back(src);
			}
		}
	}
}

} // namespace

std::optional<thruster_flare_info>& lens_flare_lab_thruster_flare() { return Lab_thruster_flare; }

thruster_flare_info lens_flare_thruster_settings(int species_idx)
{
	if (Lab_thruster_flare) {
		return *Lab_thruster_flare;
	}
	if (SCP_vector_inbounds(Species_info, species_idx)) {
		return Species_info[species_idx].thruster_flare;
	}
	return {};
}

bool lens_flare_nozzle_apparent(const vec3d& world_pnt, const vec3d& world_norm, float radius, const vec3d& eye,
	float* apparent)
{
	vec3d to_eye;
	vm_vec_sub(&to_eye, &eye, &world_pnt);
	const float dist = vm_vec_normalize_safe(&to_eye, true);
	if (dist <= 0.0f) {
		return false;
	}

	float facing = 1.0f;
	if (!IS_VEC_NULL_SQ_SAFE(&world_norm)) {
		// Model normals do not always have unit length
		vec3d norm = world_norm;
		vm_vec_normalize(&norm);
		// The glow in model_queue_render_thrusters() has the same `* 3`
		facing = std::clamp(vm_vec_dot(&to_eye, &norm) * 3.0f, 0.0f, 1.0f);
	}
	if (facing <= 0.0f) {
		return false;
	}

	*apparent = facing * PI * radius * radius / (dist * dist);
	return true;
}

void lens_flare_gather_thruster_sources(SCP_vector<flare_source>& out, int budget)
{
	// Usually no species has thruster flares, so that case must have no cost
	const bool any_enabled = Lab_thruster_flare
		? Lab_thruster_flare->enabled
		: std::any_of(Species_info.begin(), Species_info.end(),
			  [](const species_info& species) { return species.thruster_flare.enabled; });
	if (budget <= 0 || !any_enabled) {
		return;
	}

	static SCP_vector<flare_source> candidates;
	candidates.clear();

	for (object* objp : list_range(&obj_used_list)) {
		if (objp->type == OBJ_SHIP && objp->instance >= 0) {
			gather_ship_nozzles(objp, candidates);
		}
	}

	lens_flare_commit_candidates(out, candidates, budget);
}

} // namespace graphics
