#pragma once

#include "globalincs/pstypes.h"

#include "VulkanDescriptorManager.h"
#include "VulkanPipeline.h"

#include "graphics/2d.h"
#include "graphics/material.h"

#include <vulkan/vulkan.hpp>

namespace graphics::vulkan {

/**
 * @brief Tracks current Vulkan render state
 *
 * Unlike OpenGL where state is set globally, Vulkan requires explicit
 * command buffer recording. This class tracks what state has been set
 * and what needs to be updated before draw calls.
 */
class VulkanStateTracker {
  public:
	VulkanStateTracker() = default;
	~VulkanStateTracker() = default;

	// Non-copyable
	VulkanStateTracker(const VulkanStateTracker&) = delete;
	VulkanStateTracker& operator=(const VulkanStateTracker&) = delete;

	/**
	 * @brief Initialize state tracker
	 */
	bool init(vk::Device device);

	/**
	 * @brief Shutdown and release resources
	 */
	void shutdown();

	/**
	 * @brief Begin recording for a new frame
	 * @param cmdBuffer Command buffer to record to
	 */
	void beginFrame(vk::CommandBuffer cmdBuffer);

	/**
	 * @brief End frame recording
	 */
	void endFrame();

	/**
	 * @brief Set the current render pass
	 */
	void setRenderPass(vk::RenderPass renderPass, uint32_t subpass = 0);

	/**
	 * @brief Get current render pass
	 */
	vk::RenderPass getCurrentRenderPass() const
	{
		return m_currentRenderPass;
	}

	// ========== Dynamic State ==========

	/**
	 * @brief Set viewport (dynamic state)
	 */
	void setViewport(float x, float y, float width, float height, float minDepth = 0.0f, float maxDepth = 1.0f);

	// In gr_screen units, scaled by the screen scale
	void setScreenViewport(float x, float y, float width, float height);

	// Framebuffer pixels per gr_screen unit for engine-issued viewports, scissors and clears. Above 1 only in the
	// composition pass while FSR upscales; every render pass begin resets it to 1.
	void setScreenScale(float x, float y);
	vk::Rect2D screenToFramebuffer(const vk::Rect2D& rect) const;

	// Blend alpha as coverage for the current pass (see createColorBlendAttachment()); reset by every pass begin
	void setCoverageAlpha(bool enable) { m_coverageAlpha = enable; }
	bool getCoverageAlpha() const { return m_coverageAlpha; }

	// FSR's subpixel jitter and texture LOD bias, applied only in the scene's own passes. Jittering the viewport rather
	// than the projection also moves CPU-projected backgrounds, and leaves the matrices motion vectors and the HUD use.
	void setUpscalerSceneState(float jitterX, float jitterY, float lodBias);
	float getMaterialLodBias() const { return isUpscaledScenePass() ? m_upscalerLodBias : 0.0f; }

	// The viewport in framebuffer pixels
	vk::Viewport getPixelViewport() const;
	// The same with the jitter of the upscaler, as the draw calls use it
	vk::Viewport getJitteredViewport() const;

	/**
	 * @brief Set scissor rectangle (dynamic state)
	 */
	void setScissor(int32_t x, int32_t y, uint32_t width, uint32_t height);

	/**
	 * @brief Enable or disable scissor test
	 */
	void setScissorEnabled(bool enabled);

	/**
	 * @brief Set depth bias (dynamic state)
	 */
	void setDepthBias(float constantFactor, float slopeFactor);

	/**
	 * @brief Set stencil reference value (dynamic state)
	 */
	void setStencilReference(uint32_t reference);

	/**
	 * @brief Set line width (dynamic state)
	 */
	void setLineWidth(float width);

	// ========== Pipeline State ==========

	/**
	 * @brief Bind a pipeline
	 */
	void bindPipeline(vk::Pipeline pipeline, vk::PipelineLayout layout);

	/**
	 * @brief Invalidate cached pipeline/descriptor/dynamic-state bindings after
	 * external code recorded binds directly on the command buffer.
	 *
	 * Unlike the raw recorders (which run in their own render pass and are
	 * recovered by setRenderPass()), ImGui draws into the middle of the current
	 * pass, so its vkCmdBindPipeline/vkCmdBindDescriptorSets/vkCmdSetViewport/
	 * vkCmdSetScissor calls leave this tracker's caches stale with no pass
	 * boundary to fix them. Call this immediately after such external recording
	 * so the next tracked draw rebinds everything.
	 */
	void invalidateExternalBindings();

	/**
	 * @brief Get currently bound pipeline
	 */
	vk::Pipeline getCurrentPipeline() const
	{
		return m_currentPipeline;
	}

	/**
	 * @brief Get current pipeline layout
	 */
	vk::PipelineLayout getCurrentPipelineLayout() const
	{
		return m_currentPipelineLayout;
	}

	// ========== Descriptor State ==========

	/**
	 * @brief Bind descriptor set
	 *
	 * @param dynamicOffsets Offsets for the set layout's eUniformBufferDynamic
	 *        bindings, ordered by binding number. Must hold at least
	 *        VulkanDescriptorManager::getDynamicOffsetCount(setIndex) entries --
	 *        asserted here rather than trusted, which is why this is a view and not
	 *        a bare pointer. DescriptorWriter::dynamicOffsets() and the
	 *        *_DYNAMIC_OFFSET_COUNT-sized arrays at the call sites both convert
	 *        implicitly. May be empty only for a set that declares none.
	 */
	void bindDescriptorSet(DescriptorSetIndex setIndex,
		vk::DescriptorSet set,
		ArrayView<uint32_t> dynamicOffsets = {});

	// ========== Buffer Binding ==========

	/**
	 * @brief Bind vertex buffer
	 */
	void bindVertexBuffer(uint32_t binding, vk::Buffer buffer, vk::DeviceSize offset = 0);

	/**
	 * @brief Bind index buffer
	 */
	void bindIndexBuffer(vk::Buffer buffer, vk::DeviceSize offset, vk::IndexType indexType);

	// ========== State Queries ==========

	/**
	 * @brief Get current command buffer.
	 * Asserts if no command buffer is active — rendering outside a frame is always a bug.
	 */
	vk::CommandBuffer getCommandBuffer() const
	{
		Assertion(m_cmdBuffer, "No active command buffer — rendering outside a frame?");
		return m_cmdBuffer;
	}

	/**
	 * @brief Check if scissor test is enabled
	 */
	bool isScissorEnabled() const
	{
		return m_scissorEnabled;
	}

	/**
	 * @brief Get current clear color
	 */
	static vk::ClearColorValue getClearColor()
	{
		// Don't manually store the clear color here, it's a bad idea to have two possibly desynced globals with the
		// same semantics.
		float fr = static_cast<float>(gr_screen.current_clear_color.red) / 255.0f;
		float fg = static_cast<float>(gr_screen.current_clear_color.green) / 255.0f;
		float fb = static_cast<float>(gr_screen.current_clear_color.blue) / 255.0f;
		// Honor the requested clear alpha rather than forcing opaque. Render-to-texture
		// targets (e.g. SCPUI) clear with alpha 0 to get a transparent background;
		// hardcoding 1.0 here left those targets pure black.
		float fa = static_cast<float>(gr_screen.current_clear_color.alpha) / 255.0f;
		// Apply HDR gamma if needed
		if (High_dynamic_range) {
			const float SRGB_GAMMA = 2.2f;
			fr = powf(fr, SRGB_GAMMA);
			fg = powf(fg, SRGB_GAMMA);
			fb = powf(fb, SRGB_GAMMA);
		}
		return {fr, fg, fb, fa};
	}

	// ========== Render State Tracking ==========

	/**
	 * @brief Set current zbuffer mode (for tracking)
	 */
	void setZBufferMode(gr_zbuffer_type mode)
	{
		m_zbufferMode = mode;
	}
	gr_zbuffer_type getZBufferMode() const
	{
		return m_zbufferMode;
	}

	/**
	 * @brief Set current stencil mode (for tracking)
	 */
	void setStencilMode(int mode)
	{
		m_stencilMode = mode;
	}
	int getStencilMode() const
	{
		return m_stencilMode;
	}

	/**
	 * @brief Set current cull mode (for tracking)
	 */
	void setCullMode(bool enabled)
	{
		m_cullEnabled = enabled;
	}
	bool getCullMode() const
	{
		return m_cullEnabled;
	}

	void setAlphaThreshold(float threshold)
	{
		m_alphaThreshold = threshold;
	}
	float getAlphaThreshold() const
	{
		return m_alphaThreshold;
	}

	/**
	 * @brief Set color attachment count for current render pass
	 */
	void setColorAttachmentCount(uint32_t count)
	{
		m_colorAttachmentCount = count;
	}
	uint32_t getColorAttachmentCount() const
	{
		return m_colorAttachmentCount;
	}

	/**
	 * @brief Set current MSAA sample count for pipeline creation
	 */
	void setCurrentSampleCount(vk::SampleCountFlagBits count)
	{
		m_currentSampleCount = count;
	}
	vk::SampleCountFlagBits getCurrentSampleCount() const
	{
		return m_currentSampleCount;
	}

	/**
	 * @brief Set the render area of the currently active render pass instance
	 *
	 * Updated whenever a render pass is begun (see VulkanRenderer::beginTrackedRenderPass).
	 * vkCmdClearAttachments rects must lie entirely inside the render area, so all
	 * in-pass clears clamp against this via clampToRenderArea().
	 */
	void setRenderArea(vk::Extent2D extent)
	{
		m_renderArea = extent;
	}
	vk::Extent2D getRenderArea() const
	{
		return m_renderArea;
	}

	/**
	 * @brief Intersect a clear rect with the current render area
	 * @return The clamped rect; extent 0x0 when the intersection is empty (caller must skip the clear)
	 */
	vk::Rect2D clampToRenderArea(const vk::Rect2D& rect) const;

	/**
	 * @brief Apply pending dynamic state to command buffer
	 *
	 * Must be called before every draw command to ensure dirty dynamic state
	 * (viewport, scissor, depth bias, stencil ref, line width) is flushed.
	 * applyMaterial() sets the stencil reference AFTER bindPipeline(), so if
	 * the pipeline didn't change, those changes would be lost without this.
	 */
	void applyDynamicState();

  private:
	vk::Device m_device;
	vk::CommandBuffer m_cmdBuffer;

	// Current render pass state
	vk::RenderPass m_currentRenderPass;
	uint32_t m_currentSubpass = 0;

	// Current pipeline state
	vk::Pipeline m_currentPipeline;
	vk::PipelineLayout m_currentPipelineLayout;

	// Descriptor sets
	std::array<vk::DescriptorSet, static_cast<size_t>(DescriptorSetIndex::Count)> m_boundDescriptorSets;
	// Dynamic offsets the currently-bound set was bound with, so an offset-only
	// change still forces a rebind (see bindDescriptorSet).
	std::array<std::array<uint32_t, DescriptorWriter::MAX_DYNAMIC_OFFSETS_PER_SET>,
		static_cast<size_t>(DescriptorSetIndex::Count)>
		m_boundDynamicOffsets{};

	// Only the scene's passes have the motion vector location the upscaler requires.
	bool isUpscaledScenePass() const { return m_colorAttachmentCount > PipelineConfig::VELOCITY_ATTACHMENT; }

	float m_screenScaleX = 1.0f;
	float m_screenScaleY = 1.0f;
	bool m_coverageAlpha = false;
	bool m_viewportInScreenUnits = false;

	float m_upscalerJitterX = 0.0f;
	float m_upscalerJitterY = 0.0f;
	float m_upscalerLodBias = 0.0f;

	// Dynamic state
	vk::Viewport m_viewport;
	vk::Rect2D m_scissor;
	bool m_scissorEnabled = false;
	float m_depthBiasConstant = 0.0f;
	float m_depthBiasSlope = 0.0f;
	uint32_t m_stencilReference = 0;
	float m_lineWidth = 1.0f;

	// Dirty flags for dynamic state
	bool m_viewportDirty = true;
	bool m_scissorDirty = true;
	bool m_depthBiasDirty = false;
	bool m_stencilRefDirty = false;
	bool m_lineWidthDirty = false;

	// Render state tracking (for FSO compatibility)
	gr_zbuffer_type m_zbufferMode = ZBUFFER_TYPE_NONE;
	int m_stencilMode = 0;
	bool m_cullEnabled = true;
	float m_alphaThreshold = 0.0f;
	uint32_t m_colorAttachmentCount = 1;
	vk::SampleCountFlagBits m_currentSampleCount = vk::SampleCountFlagBits::e1;
	vk::Extent2D m_renderArea;  // Extent of the active render pass instance (initialized in init())

	bool m_initialized = false;
};

// Global state tracker access
VulkanStateTracker* getStateTracker();
void setStateTracker(VulkanStateTracker* tracker);

// ========== gr_screen function pointer implementations ==========

void vulkan_zbias(int bias);
int vulkan_alpha_mask_set(int mode, float alpha);
void vulkan_set_viewport(int x, int y, int width, int height);

} // namespace graphics::vulkan
