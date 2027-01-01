#pragma once

#include "VulkanRaytracingScene.h"

#include <array>

namespace graphics::vulkan {

/**
 * @brief Lists of the lights that can reach each part of the scene
 *
 * The path tracer reads the lights at each surface. In a large battle, most lights are too far away. The grid has cubic
 * cells. Each cell has a list of the lights that can reach a point in it. The directional lights are not in the lists.
 */
struct LightGrid {
	vec3d origin = {}; // The corner with the smallest coordinates, in the space of the lights
	float cellSize = 1.0f;
	std::array<uint32_t, 3> size = {}; // in cells. All values are 0 if there is no grid.
	// Whether lights can reach a surface outside the grid. Such a surface must use all lights.
	bool lightsOutside = false;

	// Two values for each cell, and then the light indices. The first value is the position of the first index of the
	// cell. The second value has the number of current lights in the low 16 bits, and that of the previous lights in the
	// high 16 bits. The current lights come first.
	SCP_vector<uint32_t> data;
};

/**
 * @brief Make the grid for a light list
 * @param lights The lights of this frame, and then those of the last frame
 * @param currentCount The number of lights of this frame
 */
LightGrid buildLightGrid(const SCP_vector<RtLight>& lights, size_t currentCount);

} // namespace graphics::vulkan
