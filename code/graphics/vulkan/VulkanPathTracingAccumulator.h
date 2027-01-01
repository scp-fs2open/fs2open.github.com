#pragma once

#include "VulkanConstants.h"
#include "VulkanCounterBuffer.h"
#include "VulkanPostProcessing.h"
#include "VulkanRtView.h"

namespace graphics::vulkan {

/**
 * @brief The mean of the samples of many frames, for the reference path tracer and the tests
 *
 * Each frame adds samples to an image. A change of the camera, the lights, the objects or the settings starts a new
 * image. The log shows the cause, the noise and the test results. Normal play and VR do not use this class.
 */
class PathTracingAccumulator {
public:
	static constexpr uint32_t COUNTER_COUNT = 10; // Must match path-tracing-pass.sdr

	explicit PathTracingAccumulator(PostProcessContext& ctx) : m_ctx(&ctx) {}
	void destroy(); // The GPU must not use the resources

	/**
	 * @brief Get the resources for the current view
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	bool prepare(vk::CommandBuffer cmd);

	// The parts of the scene that path tracing reads, and that are not in the TLAS or in the settings
	struct Scene {
		const RtCamera& camera;
		const SCP_vector<RtLight>& lights;
		const vec3d& ambient;
		bool environment;
	};
	struct Samples {
		uint32_t first;
		uint32_t count; // 0 if the image is complete
	};
	/**
	 * @brief Reserve the samples of this frame. Call this one time for each view and frame, after prepare().
	 * @param wanted The number of samples for each pixel
	 */
	Samples addSamples(const Scene& scene, uint32_t wanted);

	// For the current view
	vk::ImageView image() const { return m_views[static_cast<size_t>(Lighting_mode)].image.view; }
	vk::DescriptorBufferInfo counters() const { return m_counters.getRegion(counterRegion()); }

private:
	struct View {
		RenderTarget image;
		uint32_t samples = 0;             // in the image
		uint32_t frames = 0;              // that added samples to the image
		std::array<uint32_t, 7> key = {}; // One hash for each part of the scene. See updateKey().
		uint32_t notFinite = 0;
	};

	static uint32_t counterRegion();
	void collectCounters(uint32_t region);
	void updateKey(const Scene& scene);

	PostProcessContext* m_ctx;
	std::array<View, static_cast<size_t>(lighting_mode::MAX_LIGHTING_MODES)> m_views;

	// One region for each frame in flight and each lighting mode
	static constexpr uint32_t COUNTER_REGIONS =
		MAX_FRAMES_IN_FLIGHT * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES);
	VulkanCounterBuffer m_counters;
	std::array<uint32_t, COUNTER_REGIONS> m_frameSamples = {}; // The value of View::samples for each region
};

} // namespace graphics::vulkan
