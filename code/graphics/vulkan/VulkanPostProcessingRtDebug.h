#pragma once

#include "VulkanRtDebugPass.h"

namespace graphics::vulkan {

/**
 * @brief Debug view of the ray tracing hit data (-gr_rt_debug 1 to 25)
 *
 * A compute shader traces one ray for each pixel of the main scene. The view then shows the surface data of the hits. A
 * pixel with no hit is dark blue.
 *
 * It can also show the G-buffer, or the difference between the two. The difference mode writes the number of different
 * pixels to the log. Magenta shows a surface that only the raster path has. Cyan shows a surface that only the rays
 * have. Yellow shows a different depth.
 */
class VulkanRtDebug final : public VulkanRtDebugPass {
public:
	// Draws the view. Call this before the deferred lights. Does nothing in the modes of the light test.
	void execute(vk::CommandBuffer cmd);

private:
	void logCounters(const Totals& totals) const override;

	bool m_reportedMode = false;
};

} // namespace graphics::vulkan
