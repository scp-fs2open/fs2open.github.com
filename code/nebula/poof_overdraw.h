#pragma once

#include "globalincs/pstypes.h"

/**
 * @brief Calculates the part of the screen that a quad covers
 *
 * The function clips the quad to the view volume, so it is also correct for a quad that surrounds the camera. It does
 * not use the depth buffer.
 *
 * @param corners The corners of a flat, convex quad in clip space, in order around the edge
 * @param near_w The distance to the near plane, which is the smallest clip space w that is visible
 * @return The covered part of the screen, 0 (nothing) to 1 (the full screen)
 */
float quad_screen_coverage(const vec4 (&corners)[4], float near_w);

struct neb2_poof_type_stats {
	SCP_string name;
	size_t drawn = 0;
	float layers = 0.0f; // the mean number of poofs of this type that are drawn on a pixel
};

struct neb2_poof_stats {
	bool valid = false; // false if no poofs were rendered since the stats were last taken
	size_t total = 0;
	size_t drawn = 0;
	size_t skipped_invisible = 0; // in front of the camera, but too weak to change a pixel
	float layers = 0.0f;          // the mean number of poofs that are drawn on a pixel
	SCP_vector<neb2_poof_type_stats> types;
};

/**
 * @brief Gets the stats of the last poof render and clears them
 *
 * The engine collects these stats only while frame profiling is active.
 */
neb2_poof_stats neb2_take_poof_stats();
