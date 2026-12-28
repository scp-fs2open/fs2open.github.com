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
