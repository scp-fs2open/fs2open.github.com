#pragma once

#include "VulkanDeferredLights.h"
#include "VulkanRtDebugPass.h"

namespace graphics::vulkan {

// The light test of the current debug mode or path tracing test
LightTest getLightTest();

/**
 * @brief Tests of the path tracer functions (-gr_rt_debug 31 to 52)
 *
 * The light test compares the light of the path tracer with the raster light. The BRDF test compares two ways to
 * integrate the BRDF.
 */
class VulkanLightTest final : public VulkanRtDebugPass {
public:
	// Draws the result. Call this after the deferred lights, with the lights of the scene. Does nothing in the other modes.
	void execute(vk::CommandBuffer cmd, const SCP_vector<RtLight>& lights);
	void shutdown();

private:
	void logCounters(const Totals& totals) const override;
	void logLightCounters(const Totals& totals) const;
	static void logBrdfCounters(const Totals& totals);
	bool isMaximum(uint32_t counter) const override;

	gr_buffer_handle m_lightBuffer;
	std::array<int, 4> m_lightCounts = {}; // for each Light_Type
};

} // namespace graphics::vulkan
