#pragma once

#include "VulkanCounterBuffer.h"
#include "VulkanPostProcessing.h"

#include "graphics/2d.h"

namespace graphics::vulkan {

// -gr_rt_debug has two digits: the source and the channel. The values must match rt-debug-c.sdr and light-test-c.sdr.
enum class RtDebugSource {
	Traced,        // The surface data of the ray hits
	GBuffer,       // The surface data of the raster path
	Difference,    // The difference between the two
	Light,         // The light test
	LightShadowed, // The light test with shadows
	Brdf,          // The BRDF test
};
RtDebugSource getRtDebugSource();
int getRtDebugChannel();

// Whether -gr_rt_debug selects a mode that exists
bool isRtDebugModeValid();

/**
 * @brief The common part of the ray tracing debug views
 *
 * A compute shader draws an image for the main scene, and the final blit shows the image and not the scene. The shader can
 * also increase counters. The pass adds the counters of some frames, and then the derived class writes them to the log.
 */
class VulkanRtDebugPass {
public:
	void init(PostProcessContext& ctx, const RenderTarget& sceneColor, const VulkanDeferredGBuffer& gbuffer)
	{
		m_ctx = &ctx;
		m_sceneColor = &sceneColor;
		m_gbuffer = &gbuffer;
	}
	void shutdown();

	// The view to show, or a null view if the pass drew nothing in the current frame
	vk::ImageView outputView() const;

protected:
	VulkanRtDebugPass() = default;
	~VulkanRtDebugPass() = default;

	struct Lights {
		vk::DescriptorBufferInfo buffer;
		uint32_t count = 0;
	};

	/**
	 * @brief Draw the image for the current view
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param shader The compute shader. It must include rt-debug.sdr.
	 * @param lights Null for a shader that does not read the lights and their result
	 */
	void draw(vk::CommandBuffer cmd, shader_type shader, const Lights* lights);

	// Sufficient for each shader
	static constexpr uint32_t COUNTER_COUNT = 160;
	struct Totals {
		std::array<uint64_t, COUNTER_COUNT> counters = {};
		uint32_t frames = 0;
	};
	virtual void logCounters(const Totals& totals) const = 0;
	// Whether the total of a counter is the largest value of the frames, and not the sum
	virtual bool isMaximum(uint32_t /*counter*/) const { return false; }

private:
	bool createResources();
	bool createLayouts();
	void collectCounters(uint32_t frame);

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
	Totals m_totals;
};

} // namespace graphics::vulkan
