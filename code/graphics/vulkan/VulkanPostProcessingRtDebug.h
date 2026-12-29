#pragma once

#include "VulkanCounterBuffer.h"
#include "VulkanPostProcessing.h"
#include "VulkanRtView.h"

namespace graphics::vulkan {

// The light test of the current debug mode or path tracing test
LightTest getLightTest();

/**
 * @brief Debug view of the ray tracing hit data (-gr_rt_debug)
 *
 * A compute shader traces one ray for each pixel of the main scene. The final blit then shows the surface data of
 * the hits and not the scene. A pixel with no hit is dark blue.
 *
 * It can also show the G-buffer, or the difference between the two. The difference mode writes the number of different
 * pixels to the log. Magenta shows a surface that only the raster path has. Cyan shows a surface that only the rays
 * have. Yellow shows a different depth.
 *
 * The light test compares the light of the path tracer with the raster light. The BRDF test compares two ways to
 * integrate the BRDF.
 */
class VulkanRtDebug {
public:
	void init(PostProcessContext& ctx, const RenderTarget& sceneColor, const VulkanDeferredGBuffer& gbuffer)
	{
		m_ctx = &ctx;
		m_sceneColor = &sceneColor;
		m_gbuffer = &gbuffer;
	}
	void shutdown();

	// Whether -gr_rt_debug selects a mode that execute() can show
	static bool isModeValid();

	/**
	 * @brief Trace the current view
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param lights Null before the deferred lights. After them, the lights of the scene. Each debug mode runs in only
	 * one of the two calls.
	 */
	void execute(vk::CommandBuffer cmd, const SCP_vector<RtLight>* lights);

	// The view to show, or a null view if execute() drew nothing in the current frame
	vk::ImageView outputView() const;

private:
	bool createLayouts();
	void collectCounters(uint32_t frame);
	void logCounters();
	void logSurfaceCounters();
	void logLightCounters();
	void logBrdfCounters();

	// Sufficient for each mode. See VulkanPostProcessingRtDebug.cpp.
	static constexpr uint32_t COUNTER_COUNT = 160;

	PostProcessContext* m_ctx = nullptr;
	const RenderTarget* m_sceneColor = nullptr;
	const VulkanDeferredGBuffer* m_gbuffer = nullptr;
	RenderTarget m_output;
	vk::UniqueDescriptorSetLayout m_setLayout;
	vk::UniquePipelineLayout m_pipelineLayout;
	bool m_failed = false;
	uint64_t m_outputFrame = UINT64_MAX;

	// One region for each frame in flight
	VulkanCounterBuffer m_counters;
	std::array<uint64_t, COUNTER_COUNT> m_totals = {};
	uint32_t m_totalFrames = 0;

	gr_buffer_handle m_lightBuffer;
	std::array<int, 4> m_lightCounts = {}; // for each Light_Type
};

} // namespace graphics::vulkan
