#pragma once

#include "VulkanPostProcessing.h"
#include "VulkanRtView.h"

namespace graphics::vulkan {

/**
 * @brief Removes the noise of the traced light of the main scene
 *
 * The path tracer writes an estimate without noise to traceImage(2) and traceImage(3), and the ratio of the traced light
 * to it to traceImage(0) and traceImage(1). The first image of each pair is diffuse, and the second one is specular. The
 * first pass adds the ratio of earlier frames. The next passes filter it, and the last pass writes the complete image. The shaders are
 * denoise-temporal-c.sdr and denoise-filter-c.sdr. The denoiser needs the motion that the geometry draws.
 */
class VulkanDenoiser {
public:
	void init(PostProcessContext& ctx, const RenderTarget& sceneColor, const VulkanDeferredGBuffer& gbuffer,
		const RenderTarget& drawnMotion)
	{
		m_ctx = &ctx;
		m_sceneColor = &sceneColor;
		m_gbuffer = &gbuffer;
		m_drawnMotion = &drawnMotion;
	}
	void shutdown();

	/**
	 * @brief Get all resources for the current view. See getPathTracingView().
	 * @return false if the denoiser cannot run in this frame
	 */
	bool prepare(vk::CommandBuffer cmd);

	/**
	 * @brief Filter the noisy light and add it to the composite image
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param camera The camera of the path tracer
	 * @param pixelAngle The cone angle of a pixel in radians
	 * @param output Gets the result. A storage image in the general layout.
	 */
	void execute(vk::CommandBuffer cmd, const RtCamera& camera, float pixelAngle, vk::ImageView output);

	// Valid after prepare(). Storage images in the general layout.
	static constexpr uint32_t TRACE_IMAGE_COUNT = 4;
	vk::ImageView traceImage(uint32_t index) const { return m_images[index].view; }

private:
	// Indices of m_images, which all views share. Light has two images: diffuse and specular.
	static constexpr uint32_t NOISY = 0;
	static constexpr uint32_t ESTIMATE = 2;
	static constexpr uint32_t FILTER_A = 4;
	static constexpr uint32_t FILTER_B = 6;
	static constexpr uint32_t FILTER_GUIDE = 8;
	static constexpr uint32_t IMAGE_COUNT = 9;
	// Indices of History::images. Each part has the images of two frames.
	static constexpr uint32_t HISTORY_LIGHT = 0;
	static constexpr uint32_t HISTORY_MOMENTS = 4;
	static constexpr uint32_t HISTORY_GEOMETRY = 6;
	static constexpr uint32_t HISTORY_IMAGE_COUNT = 8;
	static constexpr uint32_t PASS_COUNT = 7;

	struct History {
		std::array<RenderTarget, HISTORY_IMAGE_COUNT> images; // Created at the first use of the view
		uint32_t current = 0; // The images that this frame writes
		bool valid = false;
		uint32_t lastScene = 0;
		uint32_t lastResets = 0;
		std::array<float, 4> lastViewport = {};
		std::array<float, 2> previousJitter = {};
	};

	bool createLayouts();

	PostProcessContext* m_ctx = nullptr;
	const RenderTarget* m_sceneColor = nullptr;
	const VulkanDeferredGBuffer* m_gbuffer = nullptr;
	const RenderTarget* m_drawnMotion = nullptr;
	std::array<RenderTarget, IMAGE_COUNT> m_images;
	std::array<History, PATH_TRACING_VIEWS> m_histories;
	vk::UniqueDescriptorSetLayout m_setLayout;
	vk::UniquePipelineLayout m_pipelineLayout;
	bool m_failed = false;

	// From prepare()
	vk::Pipeline m_temporalPipeline;
	vk::Pipeline m_filterPipeline;
	std::array<vk::DescriptorSet, PASS_COUNT> m_sets;
};

} // namespace graphics::vulkan
