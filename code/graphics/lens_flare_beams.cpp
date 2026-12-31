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
	// The editors do not initialize the list of beams
	if (budget <= 0 || Beam_count <= 0) {
		return;
	}

	static SCP_vector<flare_source> candidates;
	candidates.clear();

	for (const beam* b : list_range(&Beam_used_list)) {
		// The objp of a floating beam is null
		if (b->objp != nullptr && b->objp == Viewer_obj && !(Viewer_mode & VM_TOPDOWN)) {
			continue;
		}

		beam_muzzle_glow glow;
		if (!beam_get_muzzle_glow(b, &glow)) {
			continue;
		}

		const float dist_sq = vm_vec_dist_squared(&glow.pos, &Eye_position);
		if (dist_sq <= 0.0f) {
			continue;
		}

		flare_source src;
		src.pos = glow.pos;
		src.color = glow.color;
		const float apparent = PI * glow.radius * glow.radius / dist_sq;
		src.intensity = glow.intensity * MIN(apparent / Reference_apparent, Max_apparent_ratio);
		src.visibility = MIN(glow.intensity, 1.0f);
		src.kind = flare_source_kind::beam;
		src.index = b->objnum;
		candidates.push_back(src);
	}

	lens_flare_commit_candidates(out, candidates, budget);
}

} // namespace graphics
