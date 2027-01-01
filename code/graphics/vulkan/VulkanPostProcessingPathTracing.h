#pragma once

#include "VulkanPathTracingAccumulator.h"
#include "VulkanPostProcessingDenoiser.h"

#include "graphics/path_tracing.h"

#include <memory>
#include <optional>

namespace graphics::vulkan {

/**
 * @brief The modes of graphics/path_tracing.h
 *
 * The reference path tracer replaces the light in the composite image of the main scene. It traces the camera rays and
 * all bounces. The emissive image stays, because it contains the background and all surfaces that rays cannot hit.
 * Each frame adds samples to an accumulation image. A change of the camera, the lights, the objects or the settings
 * starts a new image. The log shows the cause.
 *
 * The direct light mode adds the light of the light list to the composite image. The surfaces come from the G-buffer.
 * The raster path still draws the ambient light and the environment light. The global illumination mode also replaces
 * these, and the paths then have bounces.
 *
 * The cockpit pass has its own camera and G-buffer, so it is a separate view. It has no reference path tracer.
 */
class VulkanPathTracing {
public:
	void init(PostProcessContext& ctx, const RenderTarget& sceneColor, const VulkanDeferredGBuffer& gbuffer,
		const RenderTarget& drawnMotion)
	{
		m_ctx = &ctx;
		m_sceneColor = &sceneColor;
		m_gbuffer = &gbuffer;
		m_denoiser.init(ctx, sceneColor, gbuffer, drawnMotion);
	}
	void shutdown();

	/**
	 * @brief Get all resources for the current view. Call this before the raster lights.
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param lightTest An active test needs the raster lights, so only the reference runs during a test
	 * @return The light that the raster path must draw. execute() adds the other light.
	 */
	RasterLight prepare(vk::CommandBuffer cmd, const LightTest& lightTest);

	/**
	 * @brief Trace the current view and copy the result to the composite image. Does nothing if prepare() failed.
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param lights The lights of the scene
	 */
	void execute(vk::CommandBuffer cmd, const SCP_vector<RtLight>& lights);

private:
	// The passes and values for one view. prepare() makes the plan, and execute() uses it.
	struct Plan {
		vk::Pipeline trace;
		vk::Pipeline bounce;      // Null if the trace does the complete work
		vk::Pipeline lightChange; // Only with the denoiser
		vk::DescriptorSet passSet;
		RasterLight rasterLight = RasterLight::All;
		int samples = 1; // for each pixel
		int maxBounces = 0;
		bool reference = false;
		bool accumulate = false;
		bool denoise = false;
		bool ambient = false; // Whether the paths collect the ambient light and the environment light
	};
	struct TraceLights {
		SCP_vector<RtLight> all; // The current lights, and then the lights of the last frame
		uint32_t previousCount = 0;
		uint32_t previousDirectionalCount = 0;
		bool changed = false;
	};

	bool createLayouts();
	bool createPlaceholders(vk::CommandBuffer cmd);
	std::optional<Plan> makePlan(const LightTest& lightTest);
	TraceLights addPreviousLights(const SCP_vector<RtLight>& lights);

	struct View {
		SCP_vector<RtLight> previousLights; // of the last frame with the denoiser
		vec3d previousOrigin = vmd_zero_vector; // of previousLights in the world
	};

	PostProcessContext* m_ctx = nullptr;
	const RenderTarget* m_sceneColor = nullptr;
	const VulkanDeferredGBuffer* m_gbuffer = nullptr;
	VulkanDenoiser m_denoiser;
	std::unique_ptr<PathTracingAccumulator> m_accumulator; // Only after the first use of the reference or a test
	std::array<View, PATH_TRACING_VIEWS> m_views; // See getPathTracingView()
	RenderTarget m_output;
	RenderTarget m_placeholderImage;
	VulkanCounterBuffer m_placeholderCounters;
	vk::UniqueDescriptorSetLayout m_setLayout;
	vk::UniquePipelineLayout m_pipelineLayout;
	gr_buffer_handle m_lightBuffer;
	gr_buffer_handle m_gridBuffer; // See LightGrid
	bool m_failed = false;
	std::optional<Plan> m_plan; // Empty if execute() must do nothing
	uint32_t m_randomIndex = 0; // The direct light mode uses different random numbers in each view and frame
};

} // namespace graphics::vulkan
