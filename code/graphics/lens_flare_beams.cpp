#include "lens_flare.h"
#include "lens_flare_internal.h"

#include "globalincs/linklist.h"
#include "globalincs/systemvars.h"
#include "object/object.h"
#include "render/3d.h"
#include "weapon/beam.h"

// Beam muzzles as lens-flare sources. There is no table option: a beam without a muzzle light or
// without a muzzle radius has no flare.

namespace graphics {

void lens_flare_gather_beam_sources(SCP_vector<flare_source>& out, int budget)
{
	if (budget <= 0) {
		return;
	}

	static SCP_vector<flare_source> candidates;
	candidates.clear();

	for (const object* objp : list_range(&obj_used_list)) {
		if (objp->type != OBJ_BEAM || objp->instance < 0 || objp->instance >= MAX_BEAMS) {
			continue;
		}
		const beam& b = Beams[objp->instance];

		// The objp of a floating beam is null
		if (b.objp != nullptr && b.objp == Viewer_obj && viewer_mode_is_cockpit()) {
			continue;
		}

		beam_muzzle_glow glow;
		if (!beam_get_muzzle_glow(&b, &glow)) {
			continue;
		}

		const float dist_sq = vm_vec_dist_squared(&glow.pos, &Eye_position);
		if (dist_sq <= 0.0f) {
			continue;
		}

		flare_source src;
		src.pos = glow.pos;
		src.color = glow.color;
		src.intensity = glow.intensity * lens_flare_apparent_ratio(PI * glow.radius * glow.radius / dist_sq);
		src.visibility = MIN(glow.intensity, 1.0f);
		src.kind = flare_source_kind::beam;
		src.index = OBJ_INDEX(objp);
		candidates.push_back(src);
	}

	lens_flare_commit_candidates(out, candidates, budget);
}

} // namespace graphics
