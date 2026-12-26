#pragma once

#include "globalincs/pstypes.h"
#include "graphics/cortao_params.h"
#include "lighting/lighting.h"
#include "VulkanMemory.h"
#include "VulkanConstants.h"
#include "VulkanPerFrameUbo.h"
#include "VulkanRaytracingScene.h"

#include <array>
#include <vulkan/vulkan.hpp>


namespace graphics {
struct deferred_light_data;
}

namespace graphics::vulkan {

struct RenderTarget;

/**
 * @brief Shared drawing infrastructure for post-processing subsystems
 *
 * Bundles the handles and helpers that every post-processing pass needs
 * (logical device, memory manager, scene geometry, samplers, the per-draw
 * scratch UBO ring, and the image/fullscreen-draw helpers). Owned by
 * VulkanPostProcessor and intended to be passed by reference to the
 * individual subsystem passes as they are extracted into their own types.
 */
struct PostProcessContext {
	vk::Device device;
	VulkanMemoryManager* memoryManager = nullptr;
	vk::Extent2D sceneExtent;
	// Everything from tonemapping to the final blit. Larger than the scene while FSR upscales.
	vk::Extent2D outputExtent;
	vk::Format depthFormat = vk::Format::eUndefined;

	// True when the renderer negotiated an HDR10 swap chain. Drives fp16 LDR
	// intermediates and the HDR scene-tonemap path.
	bool hdrActive = false;
	// Display-referred LDR intermediate format: fp16 in HDR (so the scene can
	// carry values above paper white), 8-bit UNORM in SDR.
	vk::Format ldrFormat = LDR_COLOR_FORMAT;

	// Shared samplers for post-processing texture reads
	vk::Sampler linearSampler;   // maxLod=0
	vk::Sampler mipmapSampler;   // mipmap support (bloom)

	// Per-draw scratch UBO ring shared by all fullscreen effect passes.
	// Per-frame-in-flight regions (see PerFrameUboRing) so the CPU never
	// overwrites slots the previous frame's GPU work is still reading. The
	// cursor is reset exactly once per frame in VulkanPostProcessor::beginFrame()
	// -- the slot budget below covers ALL fullscreen passes of one frame
	// (fog/volumetrics mid-scene + bloom/tonemap/AA/lightshafts/post-effects).
	//
	// Slot size must fit the largest fullscreen-pass UBO: volumetric_fog_data
	// (guarded by a static_assert in VulkanPostProcessingFog.cpp).
	static constexpr size_t   SCRATCH_UBO_SLOT_SIZE = 512; // multiple of minUniformBufferOffsetAlignment
	static constexpr uint32_t SCRATCH_UBO_MAX_SLOTS = 32;
	PerFrameUboRing scratchRing;

	/**
	 * @brief Destroy a RenderTarget's view/image/allocation and reset its fields
	 *
	 * Safe to call on a partially-created or already-destroyed target.
	 */
	void destroyTarget(RenderTarget& rt) const;

	/**
	 * @brief Create a single-mip 2D image + view backed by GPU-only memory
	 */
	bool createImage(uint32_t width, uint32_t height, vk::Format format,
	                 vk::ImageUsageFlags usage, vk::ImageAspectFlags aspect,
	                 vk::Image& outImage, vk::ImageView& outView,
	                 VulkanAllocation& outAllocation,
	                 vk::SampleCountFlagBits sampleCount = vk::SampleCountFlagBits::e1)
	                 const;

	/**
	 * @brief Draw a fullscreen triangle through the post-processing pipeline
	 *
	 * Begins/ends the given render pass and binds material + per-draw sets.
	 * Optional UBO data is written into the next scratch UBO slot.
	 *
	 * @param sampleCount Pipeline sample count; only needed when renderPass is a
	 *                    multisampled render pass (e.g. an MSAA G-buffer pass).
	 * @param bindGlobalSet Also allocate/write/bind the Global descriptor set.
	 *                      Normal callers rely on Set 0 already being bound from
	 *                      frame setup; pass true for draws that may run before
	 *                      that binding happened this frame (e.g. mid-G-buffer-pass
	 *                      copies that run ahead of any material draw).
	 * @param clearColor When set, clears color attachment 0 to this RGBA value via
	 *                   vkCmdClearAttachments immediately after beginning the render
	 *                   pass, regardless of the render pass's own loadOp. For passes
	 *                   whose shader discards some pixels (e.g. SMAA edge detection)
	 *                   and therefore can't rely on loadOp=eDontCare leaving them at
	 *                   any particular value.
	 */
	void drawFullscreenTriangle(vk::CommandBuffer cmd, vk::RenderPass renderPass,
	                            vk::Framebuffer framebuffer, vk::Extent2D extent,
	                            int shaderType,
	                            vk::ImageView textureView, vk::Sampler sampler,
	                            const void* uboData, size_t uboSize,
	                            int blendMode,
	                            unsigned int shaderFlags = 0,
	                            vk::SampleCountFlagBits sampleCount = vk::SampleCountFlagBits::e1,
	                            bool bindGlobalSet = false,
	                            const std::array<float, 4>* clearColor = nullptr);

	/**
	 * @brief Draw a fullscreen triangle sampling multiple textures
	 *
	 * Like drawFullscreenTriangle, but binds `viewCount` textures (all through
	 * the shared linear sampler) as elements 0..viewCount-1 of the
	 * Material.TextureArray binding, for shaders that need more than one input
	 * (e.g. SMAA's blending-weight/neighborhood-blending passes).
	 */
	void drawFullscreenTriangleMulti(vk::CommandBuffer cmd, vk::RenderPass renderPass,
	                                 vk::Framebuffer framebuffer, vk::Extent2D extent,
	                                 int shaderType,
	                                 const vk::ImageView* views, uint32_t viewCount,
	                                 const void* uboData, size_t uboSize,
	                                 vk::Sampler sampler = nullptr,
	                                 uint32_t colorAttachmentCount = 1,
	                                 int blendMode = ALPHA_BLEND_NONE);

	/**
	 * @brief Generate a mip chain for an image (transitions mip 0 first)
	 */
	static void generateMipmaps(vk::CommandBuffer cmd, vk::Image image,
	                            uint32_t width, uint32_t height, uint32_t mipLevels);

	/**
	 * @brief Create the shared scratch UBO used by drawFullscreenTriangle
	 * @return false on failure (caller should treat as fatal)
	 */
	bool initScratchUBO();
	void shutdownScratchUBO();
};

/**
 * @brief A single-mip 2D color/depth render target (image + view + allocation)
 *
 * Shared value type used by the post-processor and its subsystems.
 */
struct RenderTarget {
	vk::Image image;
	vk::ImageView view;
	VulkanAllocation allocation;
	vk::Format format = vk::Format::eUndefined;
	uint32_t width = 0;
	uint32_t height = 0;
};

/**
 * @brief Distortion ping-pong textures (32x32 RGBA8)
 *
 * Self-contained subsystem: owns two ping-pong textures plus a LINEAR/REPEAT
 * sampler, and scrolls/refreshes them on a ~30ms timer to match OpenGL's
 * gr_opengl_update_distortion(). Thruster rendering samples the most recently
 * written texture via getTextureInfo().
 */
class VulkanDistortion {
public:
	bool init(PostProcessContext& ctx);
	void shutdown();

	/**
	 * @brief Advance the ping-pong textures (no-op until the ~30ms timer fires)
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param frametime Time since last frame in seconds
	 */
	void update(vk::CommandBuffer cmd, float frametime);

	bool isInitialized() const { return m_initialized; }

	/**
	 * @brief DescriptorImageInfo for the current (most recently written) texture
	 *
	 * Returns a default-constructed info if not initialized.
	 */
	vk::DescriptorImageInfo getTextureInfo() const;

private:
	PostProcessContext* m_ctx = nullptr;
	std::array<RenderTarget, 2> m_tex;
	int m_switch = 0;          // Which texture is the current read source
	float m_timer = 0.0f;      // Accumulator for ~30ms update interval
	vk::Sampler m_sampler;     // LINEAR filter, REPEAT wrapping
	bool m_initialized = false;
	bool m_firstUpdate = true; // First update needs eUndefined old layout
};

/**
 * @brief Cascaded shadow map (depth-only, hardware PCF) render target
 *
 * Self-contained, lazily-initialized subsystem: owns the layered depth array
 * image, its comparison sampler, render pass, and layered framebuffer. Sized
 * from the current Shadow_quality and the current total cascade count
 * (Num_shadow_cascades + Num_cockpit_shadow_cascades) on init.
 */
class VulkanShadowMap {
public:
	/**
	 * @brief Lazily create shadow resources (sized from Shadow_quality)
	 * @return false if shadows are disabled or creation failed
	 */
	bool init(PostProcessContext& ctx);
	void shutdown();

	bool isInitialized() const { return m_initialized; }
	int textureSize() const { return m_textureSize; }
	vk::ImageView depthView() const { return m_depth.view; }
	vk::Image depthImage() const { return m_depth.image; }
	vk::Sampler compareSampler() const { return m_compareSampler; }
	vk::Sampler rawSampler() const { return m_rawSampler; }
	vk::RenderPass renderPass() const { return m_renderPass; }
	vk::Framebuffer framebuffer() const { return m_framebuffer; }

private:
	PostProcessContext* m_ctx = nullptr;
	RenderTarget m_depth;   // D32F, 2D array (Num_shadow_cascades + Num_cockpit_shadow_cascades layers)
	vk::Sampler m_compareSampler; // Depth-compare sampler for hardware PCF (sampler2DArrayShadow)
	vk::Sampler m_rawSampler;     // Non-compare sampler on the same view, for PCSS blocker search
	vk::RenderPass m_renderPass;
	vk::Framebuffer m_framebuffer;
	int m_textureSize = 0;
	bool m_initialized = false;
};

/**
 * @brief HDR bloom (bright-pass → mip blur → additive composite)
 *
 * Self-contained subsystem owning two half-resolution mip chains plus the
 * bloom/composite render passes. Composites additively back into the scene
 * color target, which is owned by the post-processor and referenced here.
 */
class VulkanBloom {
public:
	static constexpr int MAX_MIP_BLUR_LEVELS = 4;

	/**
	 * @brief Create bloom resources (sized to half the scene extent)
	 * @param sceneColor Scene HDR color target to composite into (must outlive this)
	 */
	bool init(PostProcessContext& ctx, const RenderTarget& sceneColor);
	void shutdown();

	// The caller follows up with resize(), which rebuilds the framebuffer around it.
	void setSceneColor(const RenderTarget& sceneColor) { m_sceneColor = &sceneColor; }

	/**
	 * @brief Recreate the extent-sized targets/framebuffers (render passes kept)
	 *
	 * Device must be idle. Returns false on failure (caller should shut the
	 * subsystem down).
	 */
	bool resize();

	/**
	 * @brief Run the full bloom chain and composite it onto the scene color
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void execute(vk::CommandBuffer cmd);

	bool isInitialized() const { return m_initialized; }

private:
	bool createTargets();
	void destroyTargets();
	vk::Framebuffer sceneColorFramebuffer();

	struct BloomTarget {
		vk::Image image;
		VulkanAllocation allocation;
		vk::ImageView fullView;                                          // All mips (textureLod sampling)
		std::array<vk::ImageView, MAX_MIP_BLUR_LEVELS> mipViews = {};    // Per-mip views (framebuffer attachment)
		std::array<vk::Framebuffer, MAX_MIP_BLUR_LEVELS> mipFramebuffers = {};
	};

	PostProcessContext* m_ctx = nullptr;
	const RenderTarget* m_sceneColor = nullptr;
	std::array<BloomTarget, 2> m_tex;          // Half-res RGBA16F, 4 mip levels
	uint32_t m_width = 0;                       // Half of scene width
	uint32_t m_height = 0;                      // Half of scene height
	vk::RenderPass m_renderPass;               // Color-only RGBA16F, loadOp=eDontCare
	vk::RenderPass m_compositeRenderPass;      // Color-only RGBA16F, loadOp=eLoad (additive to scene)
	// Scene color as attachment for bloom composite, for each scene color seen (in VR, FSR has one for each eye)
	SCP_vector<std::pair<vk::ImageView, vk::Framebuffer>> m_sceneColorFBs;
	bool m_initialized = false;
};

/**
 * @brief Deferred geometry buffer (G-buffer) + optional MSAA G-buffer & resolve
 *
 * Cohesive subsystem owning the single-sample G-buffer targets (position, normal,
 * specular, emissive, composite + a samplable normal copy) and, when MSAA is
 * enabled, the multisample G-buffer that resolves into those single-sample
 * targets. Also owns the render-pass / framebuffer builders shared by both paths.
 * Renders into the scene color (attachment 0) and scene depth, both owned by the
 * post-processor and referenced here.
 */
class VulkanDeferredGBuffer {
public:
	// ===== G-Buffer Layout Constants =====
	// Full layout:  [0]=color, [1]=position, [2]=normal, [3]=specular, [4]=emissive, [5]=composite, [6]=depth
	// MSAA layout:  [0]=color, [1]=position, [2]=normal, [3]=specular, [4]=emissive, [5]=depth (no composite)
	static constexpr uint32_t GBUF_ATT_COLOR     = 0;
	static constexpr uint32_t GBUF_ATT_POSITION  = 1;
	static constexpr uint32_t GBUF_ATT_NORMAL    = 2;
	static constexpr uint32_t GBUF_ATT_SPECULAR  = 3;
	static constexpr uint32_t GBUF_ATT_EMISSIVE  = 4;
	static constexpr uint32_t GBUF_ATT_COMPOSITE = 5; // Full layout only

	static constexpr uint32_t GBUF_COLOR_ATTACHMENT_COUNT = 6; // Full layout (with composite)
	static constexpr uint32_t MSAA_COLOR_ATTACHMENT_COUNT = 5; // MSAA layout (without composite)
	// With motion vectors the subpass has this many color locations, in both layouts. MSAA leaves location 5 unused.
	static constexpr uint32_t VELOCITY_COLOR_LOCATION_COUNT = 7;

	static constexpr vk::Format GBUF_FORMAT_COLOR     = vk::Format::eR16G16B16A16Sfloat;
	static constexpr vk::Format GBUF_FORMAT_POSITION  = vk::Format::eR16G16B16A16Sfloat;
	static constexpr vk::Format GBUF_FORMAT_NORMAL    = vk::Format::eR16G16B16A16Sfloat;
	static constexpr vk::Format GBUF_FORMAT_SPECULAR  = vk::Format::eR8G8B8A8Unorm;
	static constexpr vk::Format GBUF_FORMAT_EMISSIVE  = vk::Format::eR16G16B16A16Sfloat;
	static constexpr vk::Format GBUF_FORMAT_COMPOSITE = vk::Format::eR16G16B16A16Sfloat;

	/**
	 * @brief Create the single-sample G-buffer (sized to the scene extent)
	 * @param sceneColor Scene HDR color (attachment 0); must outlive this
	 * @param sceneDepth Scene depth attachment; must outlive this
	 */
	bool init(PostProcessContext& ctx, const RenderTarget& sceneColor, const RenderTarget& sceneDepth);
	void shutdown();

	/**
	 * @brief Recreate all extent-sized G-buffer (and, if active, MSAA)
	 * targets/framebuffers; render passes are kept. Device must be idle.
	 */
	bool resize();

	/**
	 * @brief Create the multisample G-buffer + resolve resources (lazy)
	 * @return false if MSAA is disabled or creation failed
	 */
	bool initMsaa();
	void shutdownMsaa();

	bool isInitialized() const { return m_gbufInitialized; }
	bool isMsaaInitialized() const { return m_msaaInitialized; }

	/**
	 * @brief Selects the render pass variants with a motion vector attachment for this frame
	 * @param drawnMotion The single-sample image to write into. Null selects the plain variants.
	 * @return false if the resources couldn't be created, in which case the plain variants stay selected
	 */
	bool setVelocityTarget(const RenderTarget* drawnMotion);
	bool velocityActive() const { return m_velocityActive; }
	uint32_t colorAttachmentCount() const { return m_velocityActive ? VELOCITY_COLOR_LOCATION_COUNT : GBUF_COLOR_ATTACHMENT_COUNT; }
	uint32_t msaaColorAttachmentCount() const { return m_velocityActive ? VELOCITY_COLOR_LOCATION_COUNT : MSAA_COLOR_ATTACHMENT_COUNT; }
	// Attachment indices into the clear values, since the unused MSAA location takes no attachment
	static uint32_t velocityAttachmentIndex() { return GBUF_COLOR_ATTACHMENT_COUNT; }
	uint32_t depthAttachmentIndex() const { return GBUF_COLOR_ATTACHMENT_COUNT + (m_velocityActive ? 1 : 0); }
	static uint32_t msaaVelocityAttachmentIndex() { return MSAA_COLOR_ATTACHMENT_COUNT; }
	uint32_t msaaDepthAttachmentIndex() const { return MSAA_COLOR_ATTACHMENT_COUNT + (m_velocityActive ? 1 : 0); }

	// Mid-frame layout transitions / copies (all outside a render pass)
	void transitionForResume(vk::CommandBuffer cmd);
	void copyNormal(vk::CommandBuffer cmd);
	void transitionMsaaForBegin(vk::CommandBuffer cmd);
	void transitionMsaaForResume(vk::CommandBuffer cmd);

	// G-buffer accessors
	vk::RenderPass renderPass() const { return m_velocityActive ? m_velocityRenderPass : m_gbufRenderPass; }
	vk::RenderPass renderPassLoad() const { return m_velocityActive ? m_velocityRenderPassLoad : m_gbufRenderPassLoad; }
	vk::Framebuffer framebuffer() const { return m_velocityActive ? m_velocityFramebuffer : m_gbufFramebuffer; }
	vk::ImageView positionView() const { return m_gbufPosition.view; }
	vk::ImageView normalView() const { return m_gbufNormal.view; }
	vk::ImageView specularView() const { return m_gbufSpecular.view; }
	vk::ImageView emissiveView() const { return m_gbufEmissive.view; }
	vk::ImageView compositeView() const { return m_gbufComposite.view; }
	vk::ImageView normalCopyView() const { return m_gbufNormalCopy.view; }
	vk::Image emissiveImage() const { return m_gbufEmissive.image; }
	vk::Image compositeImage() const { return m_gbufComposite.image; }
	vk::Image normalImage() const { return m_gbufNormal.image; }

	// MSAA accessors
	vk::RenderPass msaaRenderPass() const { return m_velocityActive ? m_velocityMsaaRenderPass : m_msaaGbufRenderPass; }
	vk::RenderPass msaaRenderPassLoad() const { return m_velocityActive ? m_velocityMsaaRenderPassLoad : m_msaaGbufRenderPassLoad; }
	vk::Framebuffer msaaFramebuffer() const { return m_velocityActive ? m_velocityMsaaFramebuffer : m_msaaGbufFramebuffer; }
	vk::RenderPass msaaResolveRenderPass() const { return m_velocityActive ? m_velocityResolveRenderPass : m_msaaResolveRenderPass; }
	vk::Framebuffer msaaResolveFramebuffer() const { return m_velocityActive ? m_velocityResolveFramebuffer : m_msaaResolveFramebuffer; }
	vk::ImageView msaaVelocityView() const { return m_msaaVelocity.view; }
	vk::Image msaaVelocityImage() const { return m_msaaVelocity.image; }
	vk::RenderPass msaaEmissiveCopyRenderPass() const { return m_msaaEmissiveCopyRenderPass; }
	vk::Framebuffer msaaEmissiveCopyFramebuffer() const { return m_msaaEmissiveCopyFramebuffer; }
	vk::ImageView msaaColorView() const { return m_msaaColor.view; }
	vk::ImageView msaaPositionView() const { return m_msaaPosition.view; }
	vk::ImageView msaaNormalView() const { return m_msaaNormal.view; }
	vk::ImageView msaaSpecularView() const { return m_msaaSpecular.view; }
	vk::ImageView msaaEmissiveView() const { return m_msaaEmissive.view; }
	vk::ImageView msaaDepthView() const { return m_msaaDepthView; }
	vk::Image msaaColorImage() const { return m_msaaColor.image; }
	vk::Image msaaPositionImage() const { return m_msaaPosition.image; }
	vk::Image msaaNormalImage() const { return m_msaaNormal.image; }
	vk::Image msaaSpecularImage() const { return m_msaaSpecular.image; }
	vk::Image msaaEmissiveImage() const { return m_msaaEmissive.image; }
	vk::Image msaaDepthImage() const { return m_msaaDepthImage; }

private:
	struct GbufRenderPassConfig {
		bool includeComposite;
		vk::SampleCountFlagBits samples;
		vk::AttachmentLoadOp colorLoadOp;
		vk::AttachmentLoadOp depthLoadOp;
		vk::ImageLayout colorInitialLayout;
		vk::ImageLayout colorFinalLayout;
		vk::ImageLayout depthInitialLayout;
		bool useResolveDependency = false;
		SCP_unordered_map<uint32_t, vk::AttachmentLoadOp> attachmentLoadOpOverrides = {};
		bool includeVelocity = false;
		vk::AttachmentLoadOp velocityLoadOp = vk::AttachmentLoadOp::eClear;
	};
	vk::RenderPass createGbufRenderPass(const GbufRenderPassConfig& config);
	vk::Framebuffer createGbufFramebuffer(vk::RenderPass renderPass, bool includeComposite,
	                                      bool useMsaaImages, const RenderTarget* velocity = nullptr);
	bool createVelocityRenderPasses();
	bool createVelocityTargets(const RenderTarget& drawnMotion);
	void destroyVelocityTargets();
	void destroyVelocityRenderPasses();

	bool createTargets();
	void destroyTargets();
	bool createMsaaTargets();
	void destroyMsaaTargets();

	PostProcessContext* m_ctx = nullptr;
	const RenderTarget* m_sceneColor = nullptr;
	const RenderTarget* m_sceneDepth = nullptr;

	// ---- G-Buffer (single-sample) ----
	RenderTarget m_gbufPosition;   // RGBA16F - view-space position (xyz) + AO (w)
	RenderTarget m_gbufNormal;     // RGBA16F - view-space normal (xyz) + gloss (w)
	RenderTarget m_gbufNormalCopy; // RGBA16F - samplable copy of G-buffer normal (for decals)
	RenderTarget m_gbufSpecular;   // RGBA8   - specular color (rgb) + fresnel (a)
	RenderTarget m_gbufEmissive;   // RGBA16F - emissive / pre-lit color
	RenderTarget m_gbufComposite;  // RGBA16F - light accumulation scratch buffer
	vk::RenderPass m_gbufRenderPass;      // loadOp=eClear (initial)
	vk::RenderPass m_gbufRenderPassLoad;  // loadOp=eLoad (resume after mid-pass copy)
	vk::Framebuffer m_gbufFramebuffer;
	bool m_gbufInitialized = false;

	// ---- MSAA G-buffer (multisample) + resolve ----
	RenderTarget m_msaaColor;       // RGBA16F (MS)
	RenderTarget m_msaaPosition;    // RGBA16F (MS)
	RenderTarget m_msaaNormal;      // RGBA16F (MS)
	RenderTarget m_msaaSpecular;    // RGBA8 (MS)
	RenderTarget m_msaaEmissive;    // RGBA16F (MS)
	vk::Image m_msaaDepthImage;
	vk::ImageView m_msaaDepthView;
	VulkanAllocation m_msaaDepthAlloc;
	vk::RenderPass m_msaaGbufRenderPass;        // eClear, 5 MS color + MS depth
	vk::RenderPass m_msaaGbufRenderPassLoad;    // eLoad (emissive preserved)
	vk::Framebuffer m_msaaGbufFramebuffer;
	vk::RenderPass m_msaaResolveRenderPass;     // 5 non-MSAA color + depth (via gl_FragDepth)
	vk::Framebuffer m_msaaResolveFramebuffer;
	vk::RenderPass m_msaaEmissiveCopyRenderPass;   // 1 MS color att (for upsample)
	vk::Framebuffer m_msaaEmissiveCopyFramebuffer;
	bool m_msaaInitialized = false;

	// ---- Variants with a motion vector attachment, created on first use ----
	bool m_velocityActive = false;
	RenderTarget m_msaaVelocity;
	vk::RenderPass m_velocityRenderPass;
	vk::RenderPass m_velocityRenderPassLoad;
	vk::Framebuffer m_velocityFramebuffer;
	vk::RenderPass m_velocityMsaaRenderPass;
	vk::RenderPass m_velocityMsaaRenderPassLoad;
	vk::Framebuffer m_velocityMsaaFramebuffer;
	vk::RenderPass m_velocityResolveRenderPass;
	vk::Framebuffer m_velocityResolveFramebuffer;
};

/**
 * @brief Per-pixel screen motion for FSR and the denoiser
 *
 * Holds the total motion of each pixel since last frame, in image UV units, unjittered, pointing at where the
 * pixel was. Resources are created on first use, because most configurations never need them.
 */
class VulkanMotionVectors {
public:
	static constexpr vk::Format FORMAT = vk::Format::eR16G16Sfloat;
	// What geometry draws: its motion in xy, and in z the inverse of its view depth, 1/w of its clip position. The
	// depth comes along so that it always belongs to whatever drew the motion, on any projection.
	static constexpr vk::Format DRAWN_FORMAT = vk::Format::eR16G16B16A16Sfloat;
	static constexpr vk::Format DEPTH_FORMAT = vk::Format::eR32Sfloat;
	// Well outside any real motion. Tested in motion-vector-f.sdr and msaa-f.sdr.
	static constexpr float NO_MOTION_WRITTEN = 1000.0f;

	static bool wanted();

	void init(PostProcessContext& ctx);
	void destroyTargets();
	void shutdown();

	bool createResources();
	const RenderTarget& drawnMotion() const { return m_drawnMotion; }

	// Outside a render pass, with the drawn motion attachment still in eColorAttachmentOptimal and sceneDepthCopy
	// holding this frame's final depth.
	void execute(vk::CommandBuffer cmd, vk::ImageView sceneDepthCopy);

	const RenderTarget& motion() const { return m_target; }
	const RenderTarget& depth() const { return m_depth; }

private:
	PostProcessContext* m_ctx = nullptr;
	RenderTarget m_drawnMotion;  // what geometry wrote during the scene
	RenderTarget m_target;       // the drawn motion, with camera motion filled in everywhere else
	RenderTarget m_depth;        // the depth that motion belongs to, including the cockpit, on the cockpit's projection
	vk::RenderPass m_renderPass;
	vk::Framebuffer m_framebuffer;
};

/**
 * @brief Debug view that shows all resident 2D textures through the bindless table (-gr_bindless_debug)
 *
 * A compute shader draws a grid of textures into a storage image. The final blit then shows this
 * image and not the scene. The grid shows a new page of textures at a fixed interval.
 *
 * The resources are created on first use. The image size is fixed, so a resize does not change it.
 */
class VulkanBindlessDebug {
public:
	void init(PostProcessContext& ctx) { m_ctx = &ctx; }
	void shutdown();

	/**
	 * @brief Draw the grid
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void execute(vk::CommandBuffer cmd);

	// The view to show, or a null view if the last execute() drew nothing
	vk::ImageView outputView() const { return m_outputValid ? m_output.view : vk::ImageView(); }

private:
	bool createResources();

	PostProcessContext* m_ctx = nullptr;
	RenderTarget m_output;
	vk::UniqueDescriptorSetLayout m_setLayout;
	vk::UniquePipelineLayout m_pipelineLayout;
	bool m_failed = false;
	bool m_outputValid = false;
	size_t m_loggedPage = SIZE_MAX;
};

/**
 * @brief How the light test (-gr_rt_debug 31 to 46) and PathTracingTest::Direct change the raster lights
 *
 * The test compares the light of the path tracer with the raster light. It removes the ambient and environment light.
 */
struct LightTest {
	bool active = false;
	bool shadows = false; // One ray for each light, so the lights have no size
	int onlyType = -1;    // Light_Type, or -1 for all lights
};
LightTest getLightTest();

/**
 * @brief The camera of the current view for ray tracing
 *
 * The ray direction of a pixel is forward + ndc.x * right + ndc.y * up. The origin is relative to the TLAS origin.
 */
struct RtCamera {
	vec4 origin;
	vec4 forward;
	vec4 right;
	vec4 up;
	vec4 viewport; // x, y, width, height
};
RtCamera getRtCamera(const vk::Viewport& viewport);

// The view of the surfaces in the G-buffer. The cockpit pass sets the matrices of the main scene again before its lights.
const matrix4& getRtViewMatrix();
matrix getRtViewOrientation();

// The main scene and the cockpit of each eye are separate views, because each has its own camera and history
constexpr uint32_t PATH_TRACING_VIEWS = 2 * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES);
uint32_t getPathTracingView();

// The cone angle of a pixel in radians. Includes the texture bias of the upscaler.
float getRtPixelAngle(const vk::Viewport& viewport);

// The objects that the camera of the current view can see
uint32_t getCameraRayCullMask();

// Copies data for a shader storage buffer to a buffer of the current frame. Creates the buffer if necessary. Without data,
// the buffer contains zeros, because a descriptor must be valid.
vk::DescriptorBufferInfo uploadStorageData(gr_buffer_handle& buffer, const void* data, size_t bytes);

// Copies the lights to a buffer of the current frame. Creates the buffer if necessary. It contains at least one light.
vk::DescriptorBufferInfo uploadRtLights(gr_buffer_handle& buffer, const SCP_vector<RtLight>& lights);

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
	bool resizeOutput();
	bool createCounters();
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
	vk::Buffer m_counterBuffer;
	VulkanAllocation m_counterAllocation;
	uint8_t* m_counterMapped = nullptr;
	std::array<uint64_t, COUNTER_COUNT> m_totals = {};
	uint32_t m_totalFrames = 0;

	gr_buffer_handle m_lightBuffer;
	std::array<int, 4> m_lightCounts = {}; // for each Light_Type
};

// The light that the raster path draws. The path tracer adds the other light.
enum class RasterLight {
	All,
	Ambient, // Only the ambient light, the environment light and SSAO
	None,    // Only the emissive light
};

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
	bool resizeImages(vk::CommandBuffer cmd, RenderTarget* images, size_t count);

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
	 * @return The light that the raster path must draw. execute() adds the other light.
	 */
	RasterLight prepare(vk::CommandBuffer cmd);

	/**
	 * @brief Trace the current view and copy the result to the composite image. Does nothing if prepare() failed.
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param lights The lights of the scene
	 */
	void execute(vk::CommandBuffer cmd, const SCP_vector<RtLight>& lights);

private:
	bool createLayouts();
	bool createTarget(vk::CommandBuffer cmd, RenderTarget& target, vk::Format format);
	bool resizeTargets(vk::CommandBuffer cmd, bool accumulate);
	bool createCounters();
	void collectCounters(uint32_t region);
	void updateKey(const RtCamera& camera, const SCP_vector<RtLight>& lights, const vec3d& ambient, bool environment);

	static constexpr uint32_t COUNTER_COUNT = 10;

	struct View {
		SCP_vector<RtLight> previousLights; // of the last frame with the denoiser
		vec3d previousOrigin = vmd_zero_vector; // of previousLights in the world

		RenderTarget accumulation;        // The main scene always has this image. Other views have it only during a test.
		uint32_t samples = 0;             // in the accumulation image
		uint32_t frames = 0;              // that added samples to the image
		std::array<uint32_t, 7> key = {}; // One hash for each part of the scene. See updateKey().
		uint32_t notFinite = 0;
	};

	PostProcessContext* m_ctx = nullptr;
	const RenderTarget* m_sceneColor = nullptr;
	const VulkanDeferredGBuffer* m_gbuffer = nullptr;
	VulkanDenoiser m_denoiser;
	std::array<View, PATH_TRACING_VIEWS> m_views; // See getPathTracingView()
	RenderTarget m_output;
	vk::UniqueDescriptorSetLayout m_setLayout;
	vk::UniquePipelineLayout m_pipelineLayout;
	gr_buffer_handle m_lightBuffer;
	gr_buffer_handle m_gridBuffer; // See LightGrid
	bool m_failed = false;

	// From prepare(). The set is null if execute() must do nothing.
	vk::Pipeline m_pipeline;
	vk::Pipeline m_lightBouncePipeline; // Only if hasBouncePass()
	vk::Pipeline m_lightChangePipeline; // Only with the denoiser
	vk::DescriptorSet m_passSet;
	bool m_denoise = false;

	uint32_t m_randomIndex = 0; // The direct light mode uses different random numbers in each view and frame

	// One region for each frame in flight and each lighting mode. The two eyes use the same region.
	static constexpr uint32_t COUNTER_REGIONS =
		MAX_FRAMES_IN_FLIGHT * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES);
	vk::Buffer m_counterBuffer;
	VulkanAllocation m_counterAllocation;
	uint8_t* m_counterMapped = nullptr;
	std::array<uint32_t, COUNTER_REGIONS> m_frameSamples = {}; // The value of View::samples for each region
};

/**
 * @brief FSR: temporal reconstruction of the HDR scene, ahead of bloom and tonemapping
 *
 * Owns AMD's context and the image FSR writes. Resources are created on first use.
 */
class VulkanUpscaler {
public:
	void init(PostProcessContext& ctx) { m_ctx = &ctx; }
	void destroyTargets();

	static bool wanted();
	// The contexts were made for a different version or mode than the one now chosen
	bool settingsChanged() const
	{
		return hasContext() && (m_contextProvider != Gr_upscaler_provider || m_contextMode != Gr_fsr_mode);
	}
	bool createResources();
	bool hasResources() const;
	// For the eye being rendered
	const RenderTarget& output() const;

	// Before the scene's first pass. The image offset to draw this frame with, and the texture LOD bias to go with it.
	void beginFrame(float& imageOffsetX, float& imageOffsetY, float& lodBias);
	// Outside a render pass, with all inputs in eShaderReadOnlyOptimal. Leaves the output in eShaderReadOnlyOptimal.
	// False if FSR failed, in which case the output holds nothing usable.
	bool dispatch(vk::CommandBuffer cmd, const RenderTarget& color, const RenderTarget& depth, const RenderTarget& motion);

private:
	// FSR's history is per view, so in VR each eye needs its own context, and its own output in case the upscaler reads
	// that back. In VR, both eyes' are created together, up front.
	struct View {
		void* context = nullptr; // ffxContext
		RenderTarget output;
		int jitterIndex = 0;
		float jitterX = 0.0f;
		float jitterY = 0.0f;
	};

	View& currentView();
	const View& currentView() const;
	size_t viewCount() const;
	bool hasContext() const { return m_views[0].context || m_views[1].context; }
	bool createContext(View& view);

	PostProcessContext* m_ctx = nullptr;
	std::array<View, 2> m_views;
	int m_contextProvider = 0;
	FsrMode m_contextMode = FsrMode::Off;
	int m_jitterPhaseCount = 1;
};

/**
 * @brief Deferred light accumulation (light volumes → G-buffer composite)
 *
 * Lazily-initialized subsystem owning the light-volume meshes (sphere/cylinder),
 * the per-frame deferred light UBO, and the light-accumulation render pass that
 * additively blends every scene light into the G-buffer composite. Consumes the
 * G-buffer, the shadow map, and the scene color as read-only inputs.
 */
class VulkanDeferredLighting {
public:
	/**
	 * @brief Wire dependencies (GPU resources are created lazily on first render)
	 */
	void init(PostProcessContext& ctx, const RenderTarget& sceneColor,
	          const VulkanDeferredGBuffer& gbuffer, const VulkanShadowMap& shadow);
	void shutdown();

	/**
	 * @brief Recreate the light-accumulation framebuffer after a resize
	 *
	 * The framebuffer attaches the G-buffer composite view, which the G-buffer
	 * resize just recreated. No-op while the lazy resources don't exist yet.
	 */
	bool onResize();

	/**
	 * @brief Accumulate all scene lights into the G-buffer composite
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param ssaoView The CORTAO occlusion for the ambient light, or a null view for no SSAO
	 * @param rasterLight The light to draw. rtLights() gets all lights of the scene in each case.
	 */
	void render(vk::CommandBuffer cmd, vk::ImageView ssaoView, RasterLight rasterLight);

	// The lights of the last render() call. Empty if the frame has no ray tracing hit data.
	const SCP_vector<RtLight>& rtLights() const { return m_rtLights; }

private:
	bool createLightAccumFramebuffer();
	void addRtLight(const light& l, const graphics::deferred_light_data& data);

	// Light volume meshes (sphere + cylinder for positional lights)
	struct LightVolumeMesh {
		vk::Buffer vbo;
		VulkanAllocation vboAlloc;
		vk::Buffer ibo;
		VulkanAllocation iboAlloc;
		uint32_t vertexCount = 0;
		uint32_t indexCount = 0;
	};

	bool initLightVolumes();
	bool initLightAccumPass();

	// Sized for a generous simultaneous-light budget so a large battle (many ships'
	// weapons fire, thrusters, explosions, muzzle flashes) can't silently exceed
	// it -- render()'s overflow check skips the ENTIRE light-accumulation pass for
	// the frame (every light, including directional/ambient, not just whichever
	// light pushed it over) when this is undersized. Confirmed in the wild: a
	// mission log showed "Deferred UBO overflow (270464 > 262144)" repeatedly at
	// the old 256KB size, i.e. the light count was hovering right at capacity and
	// tipping over as dynamic lights came and went, blacking out lighting for
	// those frames entirely.
	//
	// Per-light cost is (sizeof(deferred_light_data) + sizeof(matrix_uniforms)),
	// each independently rounded up to minUniformBufferOffsetAlignment (device-
	// dependent, queried at runtime in render()) -- 256 bytes is a conservative
	// upper bound seen in practice, so budget worst-case 2x that per light.
	//
	// Sized well above the ~5000-object limit because particles, glowpoints, etc.
	// can each contribute lights, so the effective ceiling is much higher than the
	// object count. At ~8MB the buffer is cheap next to the frame's render targets,
	// so we over-provision rather than risk the all-or-nothing overflow above.
	static constexpr uint32_t DEFERRED_MAX_LIGHTS = 16384;
	static constexpr uint32_t DEFERRED_UBO_SIZE = 64 * 1024 + DEFERRED_MAX_LIGHTS * 512; // ~8.06MB

	// DEFERRED_UBO_SIZE is the budget for ONE pass; the buffer holds a full-size
	// region per (frame-in-flight, lighting mode) so that no two passes ever pack
	// into the same bytes. Eventually sharing one region between the scene and
	// cockpit passes is desired, but it would first require moving the cockpit intensity/
	// radius modifiers, etc. into the shader. In VR, both eyes are recorded before either runs, so each eye gets its own
	// set of regions.
	static constexpr uint32_t DEFERRED_UBO_REGIONS = MAX_FRAMES_IN_FLIGHT * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES);

	PostProcessContext* m_ctx = nullptr;
	const RenderTarget* m_sceneColor = nullptr;
	const VulkanDeferredGBuffer* m_gbuffer = nullptr;
	const VulkanShadowMap* m_shadow = nullptr;

	SCP_vector<RtLight> m_rtLights;

	LightVolumeMesh m_sphereMesh;
	LightVolumeMesh m_cylinderMesh;

	// UBO for deferred light data (globals + lights + matrices), DEFERRED_UBO_REGIONS
	// full-size regions wide.
	vk::Buffer m_deferredUBO;
	VulkanAllocation m_deferredUBOAlloc;

	vk::RenderPass m_lightAccumRenderPass;    // Single RGBA16F color, loadOp=eLoad, additive blend
	vk::Framebuffer m_lightAccumFramebuffer;  // Composite image as attachment 0
	bool m_lightVolumesInitialized = false;
};

/**
 * @brief CORTAO screen-space ambient occlusion (see graphics/ssao.h)
 *
 * Runs the CORTAO prepass, main pass and filter pass as fullscreen fragment passes on the G-buffer,
 * before the deferred light pass. The prepass writes each mip level of the packed data buffer
 * (R32_SFLOAT that holds uint bits). The main pass writes the raw occlusion and bent normal
 * (R8G8B8A8_UNORM), and the optional filter pass filters them. The ambient light reads the last one.
 *
 * GPU resources are created on the first execute(), so a session that never enables SSAO does not
 * use memory for them. After that, they stay until shutdown, also when SSAO is turned off.
 */
class VulkanCortao {
public:
	void init(PostProcessContext& ctx, const VulkanDeferredGBuffer& gbuffer);
	void shutdown();

	/**
	 * @brief Recreate the extent-sized targets after a resize
	 *
	 * Call after the G-buffer resize. Does nothing while the resources do not exist.
	 */
	bool onResize();

	/**
	 * @brief Write the occlusion of the current G-buffer, if SSAO is enabled
	 *
	 * The G-buffer position and normal targets must be in eShaderReadOnlyOptimal.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param temporalFilterActive True when FSR runs this frame. It selects the Auto filter and noise modes.
	 * @return The occlusion view for the deferred light pass, or a null view when SSAO is not active
	 */
	vk::ImageView execute(vk::CommandBuffer cmd, bool temporalFilterActive);

private:
	bool initResources();
	bool createTargets();
	void destroyTargets();
	// The result of drawPass(). NoPipeline fails again on each frame. NoDescriptorSet comes from an
	// allocation error, which can go away on a later frame.
	enum class PassResult { Drawn, NoPipeline, NoDescriptorSet };

	PassResult drawPass(vk::CommandBuffer cmd, vk::RenderPass renderPass, vk::Framebuffer framebuffer,
	                    vk::Extent2D extent, int shaderType, unsigned int shaderFlags,
	                    const vk::ImageView* views, uint32_t viewCount, vk::DeviceSize uboOffset, vk::DeviceSize uboSize);

	static constexpr uint32_t MAX_MIP_LEVELS = CORTAO_MAX_MIP_LEVELS;
	// One UBO block for each prepass mip level, one for the main pass and one for the filter pass.
	static constexpr uint32_t UBO_BLOCKS_PER_REGION = MAX_MIP_LEVELS + 2;
	// One region for each (frame in flight, lighting mode), because the scene and the cockpit
	// passes both run CORTAO in one command buffer. In VR, each eye has UBO_REGIONS regions.
	// See DEFERRED_UBO_REGIONS.
	static constexpr uint32_t UBO_REGIONS = MAX_FRAMES_IN_FLIGHT * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES);

	PostProcessContext* m_ctx = nullptr;
	const VulkanDeferredGBuffer* m_gbuffer = nullptr;
	bool m_resourcesInitialized = false;
	// Set when the creation of the resources fails, so that execute() does not try again each frame.
	// A resize or a change of Ssao_samples clears it.
	bool m_initFailed = false;
	int m_initFailedSamples = 0;
	// A frame counter for the animated noise, the same as Cortao_frame in OpenGL. The scene and the cockpit
	// passes each count one step.
	uint64_t m_noiseFrame = 0;

	// Extent-independent resources
	vk::RenderPass m_packedRenderPass;  // R32_SFLOAT, final layout eShaderReadOnlyOptimal
	vk::RenderPass m_aoRenderPass;      // R8G8B8A8_UNORM, final layout eShaderReadOnlyOptimal
	vk::Sampler m_nearestBorderSampler; // NEAREST filter and mipmaps, transparent black border
	vk::Image m_lutImage;
	vk::ImageView m_lutView;
	VulkanAllocation m_lutAlloc;
	vk::Buffer m_ubo;
	VulkanAllocation m_uboAlloc;
	vk::DeviceSize m_uboBlockSize = 0;

	// Extent-sized resources
	vk::Image m_packedImage;
	VulkanAllocation m_packedAlloc;
	vk::ImageView m_packedFullView;
	std::array<vk::ImageView, MAX_MIP_LEVELS> m_packedMipViews{};
	std::array<vk::Framebuffer, MAX_MIP_LEVELS> m_packedMipFramebuffers{};
	uint32_t m_mipLevels = 0;
	RenderTarget m_aoRaw;               // Main pass output
	vk::Framebuffer m_aoRawFramebuffer;
	RenderTarget m_ao;                  // Filter pass output
	vk::Framebuffer m_aoFramebuffer;
};

/**
 * @brief Scene fog + volumetric nebula passes
 *
 * Lazily-initialized subsystem owning the fog render pass/framebuffer (which
 * targets the scene color) and the mipmapped emissive copy used for volumetric
 * LOD sampling. Consumes the G-buffer composite/emissive and the scene depth
 * copy, performs its own scene-depth copy, and writes into the scene color.
 */
class VulkanFog {
public:
	/**
	 * @brief Wire dependencies (GPU resources are created lazily on first render)
	 */
	void init(PostProcessContext& ctx, const RenderTarget& sceneColor,
	          const RenderTarget& sceneDepth, const RenderTarget& sceneDepthCopy,
	          const VulkanDeferredGBuffer& gbuffer);
	void shutdown();

	/**
	 * @brief Distance fog pass (composite + depth → scene color)
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void renderScene(vk::CommandBuffer cmd);

	/**
	 * @brief Volumetric nebula pass (composite + emissive mips + depth + 3D vol → scene color)
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void renderVolumetric(vk::CommandBuffer cmd);

	/**
	 * @brief Rewire extent-sized lazy resources after a resize
	 *
	 * Recreates the fog framebuffer (attaches the recreated scene color view)
	 * and drops the emissive mip chain so renderVolumetric() lazily rebuilds it
	 * at the new extent. No-op for resources that don't exist yet.
	 */
	bool onResize();

private:
	bool initFogPass();
	bool createFogFramebuffer();
	void copySceneDepth(vk::CommandBuffer cmd);
	void destroyEmissiveMipmapped();

	PostProcessContext* m_ctx = nullptr;
	const RenderTarget* m_sceneColor = nullptr;
	const RenderTarget* m_sceneDepth = nullptr;
	const RenderTarget* m_sceneDepthCopy = nullptr;
	const VulkanDeferredGBuffer* m_gbuffer = nullptr;

	vk::RenderPass m_fogRenderPass;           // Color-only RGBA16F, loadOp=eDontCare, finalLayout=eColorAttachmentOptimal
	vk::Framebuffer m_fogFramebuffer;         // Scene color as color attachment
	bool m_fogInitialized = false;

	// Mipmapped emissive copy for volumetric fog LOD sampling
	RenderTarget m_emissiveMipmapped;         // RGBA16F with full mip chain
	uint32_t m_emissiveMipLevels = 0;
	vk::ImageView m_emissiveMipmappedFullView;  // View with all mip levels
	bool m_emissiveMipmappedInitialized = false;
};

/**
 * @brief Tonemapping + FXAA + post-effects + lightshafts (the LDR pass chain)
 *
 * Self-contained subsystem owning the full-resolution LDR targets (tonemapped
 * output, luma-for-FXAA scratch, and a [0,1]-clamped detection proxy used by
 * FXAA/SMAA edge detection while HDR output is active) plus their render
 * passes/framebuffers. Reads the HDR scene color (tonemap) and scene depth
 * (lightshafts) as read-only inputs owned by the post-processor, and the
 * bloom subsystem's init state (to decide whether to reset the shared
 * scratch-UBO cursor, since bloom itself resets it when it runs).
 */
class VulkanLDR {
public:
	/**
	 * @brief Create LDR targets (sized to the scene extent)
	 */
	bool init(PostProcessContext& ctx, const RenderTarget& sceneColor, const RenderTarget& sceneDepth,
	          const VulkanBloom& bloom);
	void shutdown();

	void setSceneColor(const RenderTarget& sceneColor) { m_sceneColor = &sceneColor; }

	/**
	 * @brief Recreate the extent-sized targets/framebuffers (render passes kept)
	 *
	 * Device must be idle. Returns false on failure (caller should shut the
	 * subsystem down).
	 */
	bool resize();

	bool isInitialized() const { return m_initialized; }

	/**
	 * @brief HDR scene → Scene_ldr via the tonemapping shader
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void executeTonemap(vk::CommandBuffer cmd);

	/**
	 * @brief FXAA prepass (luma) + main pass, both operating on Scene_ldr
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void executeFXAA(vk::CommandBuffer cmd);

	/**
	 * @brief Saturation/brightness/etc. post effects: Scene_ldr -> Scene_luminance
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @return true if effects were applied (blit should read the luminance target)
	 */
	bool executePostEffects(vk::CommandBuffer cmd);

	/**
	 * @brief Lightshafts (god rays), additively blended onto Scene_ldr
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param cockpitDepth The cockpit's depth, or null when no cockpit was drawn this frame
	 */
	void executeLightshafts(vk::CommandBuffer cmd, vk::ImageView cockpitDepth);

	/**
	 * @brief Whether executeLightshafts() will draw this frame
	 * @param sunPos If not null, receives the sun's position in the pass's texture space
	 */
	bool lightshaftsActive(vec2d* sunPos = nullptr) const;

	/**
	 * @brief Buffer FXAA/SMAA edge detection should read for luma computation:
	 * the real Scene_ldr when it's already bounded to [0,1], or the compressed
	 * tonemap proxy when HDR output has left it in extended range.
	 */
	vk::ImageView getAADetectionView() const;

	bool postEffectsApplied() const { return m_postEffectsApplied; }

	// Accessors for VulkanSMAA (reuses this render pass/targets) and
	// VulkanPostProcessor::blitToSwapChain (reads the final LDR result).
	vk::RenderPass renderPass() const { return m_ldrRenderPass; }
	vk::RenderPass loadRenderPass() const { return m_ldrLoadRenderPass; }
	vk::ImageView ldrView() const { return m_sceneLdr.view; }
	vk::Framebuffer ldrFramebuffer() const { return m_sceneLdrFB; }
	vk::ImageView luminanceView() const { return m_sceneLuminance.view; }
	vk::Framebuffer luminanceFramebuffer() const { return m_sceneLuminanceFB; }

private:
	bool createTargets();
	void destroyTargets();

	PostProcessContext* m_ctx = nullptr;
	const RenderTarget* m_sceneColor = nullptr;
	const RenderTarget* m_sceneDepth = nullptr;
	const VulkanBloom* m_bloom = nullptr;

	RenderTarget m_sceneLdr;           // RGBA8 LDR after tonemapping
	RenderTarget m_sceneLuminance;     // RGBA8 LDR with luma in alpha (for FXAA)
	// RGBA8, a [0,1]-clamped copy of Scene_ldr (see executeTonemap); used only
	// as an edge-detection input for FXAA/SMAA (see getAADetectionView) so
	// their fixed luma thresholds stay valid even though Scene_ldr itself can
	// carry values above 1.0 while HDR is active. Unused (and left as a
	// duplicate of Scene_ldr's own data) when HDR is inactive.
	RenderTarget m_sceneLdrCompressed;
	vk::RenderPass m_ldrRenderPass;    // Color-only RGBA8, loadOp=eDontCare
	vk::RenderPass m_ldrLoadRenderPass; // Color-only RGBA8, loadOp=eLoad (for additive blending)
	vk::Framebuffer m_sceneLdrFB;
	vk::Framebuffer m_sceneLuminanceFB;
	vk::Framebuffer m_sceneLdrCompressedFB;
	bool m_initialized = false;
	bool m_postEffectsApplied = false; // Set per-frame by executePostEffects
};

/**
 * @brief SMAA anti-aliasing (edge detection -> blending weights -> neighborhood blend -> resolve)
 *
 * Self-contained subsystem owning the static SMAA area/search lookup textures
 * and the edge/blend-weight intermediate targets. Reuses VulkanLDR's render
 * pass and Scene_ldr/Scene_luminance targets (same format/loadOp/finalLayout),
 * so it depends on VulkanLDR rather than owning its own LDR-shaped state.
 */
class VulkanSMAA {
public:
	/**
	 * @brief Upload SMAA lookup textures and create edge/blend intermediate targets
	 * @param ldr Must already be initialized; its render pass and targets are reused.
	 */
	bool init(PostProcessContext& ctx, const VulkanLDR& ldr);
	void shutdown();

	/**
	 * @brief Recreate the extent-sized edge/blend targets and framebuffers
	 *
	 * The static area/search lookup textures are extent-independent and kept.
	 * Device must be idle. Returns false on failure (caller should shut the
	 * subsystem down).
	 */
	bool resize();

	bool isInitialized() const { return m_initialized; }

	/**
	 * @brief Run the full SMAA chain, resolving the result back into Scene_ldr
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void execute(vk::CommandBuffer cmd);

private:
	bool createTargets();
	void destroyTargets();

	PostProcessContext* m_ctx = nullptr;
	const VulkanLDR* m_ldr = nullptr;

	// Static lookup textures (uploaded once at init, never change)
	vk::Image m_smaaAreaTexImage;
	vk::ImageView m_smaaAreaTexView;
	VulkanAllocation m_smaaAreaTexAlloc;
	vk::Image m_smaaSearchTexImage;
	vk::ImageView m_smaaSearchTexView;
	VulkanAllocation m_smaaSearchTexAlloc;

	// Intermediate targets (reuse VulkanLDR's render pass: same format/loadOp/finalLayout)
	RenderTarget m_smaaEdges;  // RGBA8 edge detection output
	RenderTarget m_smaaBlend;  // RGBA8 blending weight output
	vk::Framebuffer m_smaaEdgesFB;
	vk::Framebuffer m_smaaBlendFB;
	bool m_initialized = false;
};

/**
 * @brief Manages Vulkan post-processing pipeline
 *
 * Owns offscreen render targets (HDR scene color + depth), render passes,
 * and executes post-processing passes (tonemapping, bloom, FXAA, etc.)
 * between the 3D scene rendering and the final swap chain presentation.
 */
class VulkanPostProcessor {
public:
	VulkanPostProcessor() = default;
	~VulkanPostProcessor() = default;

	// Non-copyable
	VulkanPostProcessor(const VulkanPostProcessor&) = delete;
	VulkanPostProcessor& operator=(const VulkanPostProcessor&) = delete;

	/**
	 * @brief Initialize post-processing resources
	 * @param device Vulkan logical device
	 * @param physDevice Physical device (for format checks)
	 * @param memMgr Memory manager for allocations
	 * @param extent Scene rendering resolution
	 * @param depthFormat Depth format (matches main depth buffer)
	 * @return true on success
	 */
	bool init(vk::Device device, vk::PhysicalDevice physDevice,
	          VulkanMemoryManager* memMgr, vk::Extent2D extent,
	          vk::Format depthFormat, bool hdrActive = false);

	/**
	 * @brief Shutdown and free all post-processing resources
	 */
	void shutdown();

	/**
	 * @brief Recreate all extent-sized targets/framebuffers for a new resolution
	 *
	 * Called by VulkanRenderer after a device-idle wait, when the swap chain or
	 * the FSR output size changes. Render passes, samplers, and the scratch UBO ring are extent-
	 * independent and kept alive, so every cached pipeline stays valid.
	 * Individual subsystem failures are non-fatal (the subsystem is disabled,
	 * matching init()); returns false only if the core scene targets could not
	 * be recreated.
	 *
	 * @param outputExtent Size from tonemapping on, which FSR upscales the scene to
	 */
	bool resize(vk::Extent2D newExtent, vk::Extent2D outputExtent);

	/**
	 * @brief Per-frame reset (called from VulkanRenderer::setupFrame after the frame fence wait)
	 *
	 * Resets the scratch UBO ring cursor for this frame-in-flight index. This is
	 * the ONLY place the cursor is reset -- the per-frame slot budget covers every
	 * fullscreen pass of the frame (mid-scene fog included), so subsystems must
	 * not reset it themselves.
	 */
	void beginFrame(uint32_t frameIndex) { m_ctx.scratchRing.resetCursor(frameIndex); }

	/**
	 * @brief Get the HDR scene render pass (for 3D scene rendering)
	 *
	 * This render pass has RGBA16F color + depth attachments with loadOp=eClear.
	 * Used between scene_texture_begin() and scene_texture_end().
	 */
	vk::RenderPass getSceneRenderPass() const { return m_velocityActive ? m_velocitySceneRenderPass : m_sceneRenderPass; }

	/**
	 * @brief Get the HDR scene render pass with loadOp=eLoad
	 *
	 * Compatible with getSceneRenderPass() (same formats/samples) so uses
	 * the same framebuffer. Used to resume scene rendering after
	 * copy_effect_texture interrupts the pass.
	 */
	vk::RenderPass getSceneRenderPassLoad() const { return m_velocityActive ? m_velocitySceneRenderPassLoad : m_sceneRenderPassLoad; }

	/**
	 * @brief Get the HDR scene framebuffer
	 */
	vk::Framebuffer getSceneFramebuffer() const { return m_velocityActive ? m_velocitySceneFramebuffer : m_sceneFramebuffer; }

	/**
	 * @brief Get the scene rendering extent
	 */
	vk::Extent2D getSceneExtent() const { return m_ctx.sceneExtent; }

	/**
	 * @brief Execute post-processing passes and draw result to swap chain
	 *
	 * Called after the HDR scene render pass ends and before the resumed
	 * swap chain render pass begins. Runs tonemapping (and later bloom,
	 * FXAA, etc.) then draws a fullscreen triangle to blit the result
	 * into the swap chain.
	 *
	 * The caller is responsible for:
	 * 1. Ending the HDR scene render pass before calling this
	 * 2. Beginning the resumed swap chain render pass before calling this
	 *    (the blit draws INTO the resumed pass)
	 *
	 * @param cmd Active command buffer
	 */
	void blitToSwapChain(vk::CommandBuffer cmd);

	/**
	 * @brief Final output-encode pass: composition image -> swap chain image (HDR10 leg)
	 *
	 * Begins/ends its own render pass on the swap chain framebuffer and draws a
	 * fullscreen triangle that samples the fp16 composition image, applying the
	 * user gamma/brightness slider followed by the PQ / BT.2020 (HDR10)
	 * transfer. Only called when the swap chain negotiated HDR10 output --
	 * the SDR leg uses encodeOutputSdr() instead. See
	 * VulkanRenderer::encodeToSwapChain().
	 */
	void encodeOutput(vk::CommandBuffer cmd, vk::RenderPass renderPass, vk::Framebuffer framebuffer,
	                  vk::Extent2D extent, vk::ImageView sourceView, vk::Sampler sampler,
	                  float paperwhiteNits, float peakNits, float gamma);

	/**
	 * @brief Final output-encode pass: composition image -> swap chain image (SDR leg)
	 *
	 * Begins/ends its own render pass on the swap chain framebuffer and draws a
	 * fullscreen triangle (SDR_TYPE_GAMMA_BLIT) that samples the fp16
	 * composition image -- which already carries the final display-ready
	 * sRGB-encoded frame (3D scene + menus/HUD alike) -- and applies the user
	 * gamma/brightness slider before writing it into the swap chain image.
	 * Always used for the SDR leg; there is no shader-less fast path, so the
	 * slider works uniformly regardless of device blit support.
	 */
	void encodeOutputSdr(vk::CommandBuffer cmd, vk::RenderPass renderPass, vk::Framebuffer framebuffer,
	                  vk::Extent2D extent, vk::ImageView sourceView, vk::Sampler sampler, float gamma);

  private:
	/**
	 * @brief Shared body of encodeOutput()/encodeOutputSdr()
	 *
	 * Begins/ends the given render pass on the swap chain framebuffer and draws a
	 * fullscreen triangle that samples sourceView, binding uboData into the
	 * per-draw GenericData slot from the scratch ring. The two public legs share
	 * the gamma-correct shader and differ only in shaderFlags (SDR vs
	 * HDR10_OUTPUT) + the UBO values.
	 */
	void encodeToSwapChainPass(vk::CommandBuffer cmd, vk::RenderPass renderPass, vk::Framebuffer framebuffer,
	                           vk::Extent2D extent, vk::ImageView sourceView, vk::Sampler sampler,
	                           int shaderType, unsigned int shaderFlags, const void* uboData, size_t uboSize);

  public:

	/**
	 * @brief Execute bloom post-processing passes
	 *
	 * Called after the HDR scene render pass ends and before the resumed
	 * swap chain render pass begins. Manages its own render passes internally.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void executeBloom(vk::CommandBuffer cmd) { m_bloom.execute(cmd); }

	/**
	 * @brief Execute tonemapping pass (HDR scene → LDR)
	 *
	 * Called after bloom and before FXAA. Renders to Scene_ldr (RGBA8).
	 * Must be called outside a render pass.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void executeTonemap(vk::CommandBuffer cmd) { m_ldr.executeTonemap(cmd); }

	/**
	 * @brief Execute FXAA anti-aliasing passes
	 *
	 * Called after tonemapping. Runs prepass (LDR→luminance) then
	 * FXAA main pass (luminance→LDR). Must be called outside a render pass.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void executeFXAA(vk::CommandBuffer cmd) { m_ldr.executeFXAA(cmd); }

	/**
	 * @brief Execute SMAA anti-aliasing passes
	 *
	 * Called after tonemapping (mutually exclusive with FXAA, selected via the
	 * preset latched at frame start). Runs edge detection, blending weight calculation, and
	 * neighborhood blending, then resolves the result back into Scene_ldr.
	 * Must be called outside a render pass.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void executeSMAA(vk::CommandBuffer cmd) { m_smaa.execute(cmd); }

	// Selects whether this frame's scene writes motion vectors. Before the scene's first render pass.
	void prepareMotionVectors();

	void executeMotionVectors(vk::CommandBuffer cmd)
	{
		// Only FSR uses this result. The denoiser reads the drawn motion.
		if (m_upscalerActive) {
			copySceneDepth(cmd);
			m_motionVectors.execute(cmd, m_sceneDepthCopy.view);
		}
	}

	// Makes or remakes what FSR needs when its settings change, at the start of a frame, so that it is ready before any
	// scene needs it
	void updateUpscalerResources();

	// Selects whether FSR runs for this frame's scene. After prepareMotionVectors(), which it depends on.
	void prepareUpscaler();

	void executeUpscaler(vk::CommandBuffer cmd);

	void executeBindlessDebug(vk::CommandBuffer cmd) { m_bindlessDebug.execute(cmd); }
	void executeRtDebug(vk::CommandBuffer cmd) { m_rtDebug.execute(cmd, nullptr); }
	void executeLightTest(vk::CommandBuffer cmd) { m_rtDebug.execute(cmd, &m_lighting.rtLights()); }
	void executePathTracing(vk::CommandBuffer cmd) { m_pathTracing.execute(cmd, m_lighting.rtLights()); }

	uint32_t sceneColorAttachmentCount() const
	{
		return m_velocityActive ? VulkanDeferredGBuffer::VELOCITY_COLOR_LOCATION_COUNT : 1;
	}
	// Attachment count is 2 or 3. The extra clear value is ignored on the plain passes.
	std::array<vk::ClearValue, 3> sceneClearValues() const;

	/**
	 * @brief Execute post-processing effects (saturation, brightness, etc.)
	 *
	 * Called after FXAA and before the final blit. Reads Scene_ldr, writes
	 * Scene_luminance (reused as temp target). Must be called outside a render pass.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @return true if effects were applied (blit should read Scene_luminance)
	 */
	bool executePostEffects(vk::CommandBuffer cmd) { return m_ldr.executePostEffects(cmd); }

	/**
	 * @brief Execute lightshafts (god rays) pass
	 *
	 * Called after FXAA and before post-effects. Additively blends god rays
	 * onto Scene_ldr based on sun position and depth buffer sampling.
	 * Must be called outside a render pass.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void executeLightshafts(vk::CommandBuffer cmd)
	{
		m_ldr.executeLightshafts(cmd, m_cockpitDepthValid ? m_cockpitDepth.view : nullptr);
		m_cockpitDepthValid = false;
	}

	/**
	 * @brief Update distortion ping-pong textures
	 *
	 * Called every frame from endSceneRendering(). Internally tracks a ~30ms
	 * timer. When triggered, scrolls old distortion data right by 1 pixel and
	 * injects random noise at the left edge (matching OpenGL's
	 * gr_opengl_update_distortion()). Must be called outside a render pass.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 * @param frametime Time since last frame in seconds
	 */
	void updateDistortion(vk::CommandBuffer cmd, float frametime) { m_distortion.update(cmd, frametime); }

	/**
	 * @brief Get a ready-to-use DescriptorImageInfo for the current distortion texture
	 *
	 * Returns the most recently written distortion texture (the one thrusters
	 * should read from). Returns a default-constructed info if not initialized.
	 */
	vk::DescriptorImageInfo getDistortionTextureInfo() const { return m_distortion.getTextureInfo(); }

	/**
	 * @brief Copy scene color to effect texture for distortion/soft particle sampling
	 *
	 * Must be called outside a render pass. Transitions scene color through
	 * eTransferSrcOptimal and back to eColorAttachmentOptimal (ready for resumed
	 * scene render pass). Transitions effect texture to eShaderReadOnlyOptimal.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void copyEffectTexture(vk::CommandBuffer cmd) const;

	/**
	 * @brief Copy scene depth to samplable depth copy for soft particle rendering
	 *
	 * Must be called outside a render pass. Transitions scene depth through
	 * eTransferSrcOptimal and back to eDepthStencilAttachmentOptimal. Transitions
	 * depth copy to eShaderReadOnlyOptimal for fragment shader sampling.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void copySceneDepth(vk::CommandBuffer cmd) const;

	/**
	 * @brief Copy scene depth aside so the cockpit can render on a cleared depth buffer
	 *
	 * The cockpit model shares the world with the ship hull around it, so it needs a
	 * depth buffer of its own -- OpenGL gets one by swapping the depth attachment to
	 * Cockpit_depth_texture. Here the scene depth stays the attachment and its content
	 * is parked in a backup image instead, which restoreSceneDepth() puts back.
	 *
	 * Must be called outside a render pass. Leaves scene depth in
	 * eDepthStencilAttachmentOptimal and the backup in eTransferSrcOptimal.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void saveSceneDepth(vk::CommandBuffer cmd) const;

	/**
	 * @brief Put the depth that saveSceneDepth() parked back into the scene depth buffer
	 *
	 * The post-processing passes that sample scene depth must see the scene, not the
	 * cockpit. When lightshafts will run, what the cockpit wrote is copied to m_cockpitDepth
	 * first, which that pass uses as its cockpit mask, like Cockpit_depth_texture in OpenGL.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void restoreSceneDepth(vk::CommandBuffer cmd);

	/**
	 * @brief Check if LDR targets are available (tonemapping + FXAA ready)
	 */
	bool hasLDRTargets() const { return m_ldr.isInitialized(); }

	/**
	 * @brief Get the scene color image (for layout transitions outside post-processor)
	 */
	vk::Image getSceneColorImage() const { return m_sceneColor.image; }

	/**
	 * @brief Get the scene color image view (for post-processing texture binding)
	 */
	vk::ImageView getSceneColorView() const { return m_sceneColor.view; }

	/**
	 * @brief Get the scene color sampler
	 */
	vk::Sampler getSceneColorSampler() const { return m_ctx.linearSampler; }

	/**
	 * @brief Get a ready-to-use DescriptorImageInfo for the scene effect texture
	 *
	 * Available for sampling after copyEffectTexture() has been called.
	 * Used by distortion and soft particle shaders.
	 * Returns default-constructed info if the effect texture doesn't exist.
	 */
	vk::DescriptorImageInfo getSceneEffectTextureInfo() const {
		if (!m_sceneEffect.view) return {};
		return {m_ctx.linearSampler, m_sceneEffect.view, vk::ImageLayout::eShaderReadOnlyOptimal};
	}

	/**
	 * @brief Get the scene depth copy view (for soft particle depth sampling)
	 *
	 * Available for sampling after copySceneDepth() has been called.
	 */
	vk::ImageView getSceneDepthCopyView() const { return m_sceneDepthCopy.view; }

	vk::Format getDepthFormat() const { return m_ctx.depthFormat; }

	/**
	 * @brief Check if post-processing is initialized
	 */
	bool isInitialized() const { return m_initialized; }

	// ========== Subsystem access ==========
	// Consumers that drive the deferred / shadow passes operate directly on the
	// owning subsystem (its resources, render passes, and mid-frame transitions)
	// rather than through dozens of per-resource forwarding accessors.
	VulkanDeferredGBuffer& deferred() { return m_deferred; }
	const VulkanDeferredGBuffer& deferred() const { return m_deferred; }
	VulkanShadowMap& shadow() { return m_shadow; }
	const VulkanShadowMap& shadow() const { return m_shadow; }

	// Shared draw/image helpers (fullscreen-triangle draws, image creation) for
	// free-function callers outside VulkanPostProcessor itself, e.g. the deferred
	// lighting pass driver in VulkanDeferred.cpp.
	PostProcessContext& context() { return m_ctx; }

	// ========== Deferred Light Accumulation ==========

	/**
	 * @brief Render deferred lights into the composite buffer
	 *
	 * Reads G-buffer textures, renders light volumes (fullscreen, sphere, cylinder)
	 * with additive blending into the composite attachment. Manages its own render
	 * pass internally.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void renderDeferredLights(vk::CommandBuffer cmd)
	{
		const RasterLight rasterLight = m_pathTracing.prepare(cmd);
		const vk::ImageView ssao =
			rasterLight == RasterLight::None ? vk::ImageView() : m_cortao.execute(cmd, m_upscalerActive);
		m_lighting.render(cmd, ssao, rasterLight);
	}

	// ========== Shadow Map ==========

	/**
	 * @brief Initialize shadow map resources (lazy, called on first use)
	 * @return true on success
	 */
	bool initShadowPass() { return m_shadow.init(m_ctx); }

	/**
	 * @brief Shutdown shadow map resources
	 */
	void shutdownShadowPass() { m_shadow.shutdown(); }

	/**
	 * @brief Get a ready-to-use DescriptorImageInfo for the shadow map texture
	 *
	 * Uses the shadow map's depth-compare sampler so the shader can declare
	 * this binding as sampler2DArrayShadow and get hardware PCF.
	 */
	vk::DescriptorImageInfo getShadowTextureInfo() const {
		return {m_shadow.compareSampler(), m_shadow.depthView(), vk::ImageLayout::eShaderReadOnlyOptimal};
	}

	/**
	 * @brief Get a ready-to-use DescriptorImageInfo for raw (uncompared) shadow map reads
	 *
	 * Same image view as getShadowTextureInfo(), but with compare mode off, for the PCSS
	 * blocker search (which needs actual depth values, not a compare result).
	 */
	vk::DescriptorImageInfo getShadowRawTextureInfo() const {
		return {m_shadow.rawSampler(), m_shadow.depthView(), vk::ImageLayout::eShaderReadOnlyOptimal};
	}

	// ========== Fog / Volumetric Nebula ==========

	/**
	 * @brief Render scene fog into scene color
	 *
	 * Reads composite (lit result) + depth copy -> writes scene color.
	 * Must be called outside a render pass. After return, scene color
	 * is in eColorAttachmentOptimal.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void renderSceneFog(vk::CommandBuffer cmd) { m_fog.renderScene(cmd); }

	/**
	 * @brief Render volumetric nebula fog into scene color
	 *
	 * Reads composite + mipmapped emissive + depth copy + 3D volume textures
	 * -> writes scene color. Must be called outside a render pass.
	 * After return, scene color is in eColorAttachmentOptimal.
	 *
	 * @param cmd Active command buffer (must be outside a render pass)
	 */
	void renderVolumetricFog(vk::CommandBuffer cmd) { m_fog.renderVolumetric(cmd); }

private:
	bool createSceneTargets(vk::Extent2D extent);
	void destroySceneTargets();
	bool createSceneFramebuffer();

	bool createImage(uint32_t width, uint32_t height, vk::Format format,
	                 vk::ImageUsageFlags usage, vk::ImageAspectFlags aspect,
	                 vk::Image& outImage, vk::ImageView& outView,
	                 VulkanAllocation& outAllocation,
	                 vk::SampleCountFlagBits sampleCount = vk::SampleCountFlagBits::e1)
	                 const
	{
		return m_ctx.createImage(width, height, format, usage, aspect,
		                         outImage, outView, outAllocation, sampleCount);
	}

	// G-buffer / MSAA (forwards to the VulkanDeferredGBuffer subsystem)
	bool initGBuffer() { return m_deferred.init(m_ctx, m_sceneColor, m_sceneDepth); }
	void shutdownGBuffer() { m_deferred.shutdown(); }
	bool initMSAA() { return m_deferred.initMsaa(); }
	void shutdownMSAA() { m_deferred.shutdownMsaa(); }

	// Bloom pipeline (forwards to the VulkanBloom subsystem)
	bool initBloom() { return m_bloom.init(m_ctx, m_sceneColor); }
	void shutdownBloom() { m_bloom.shutdown(); }
	static void generateMipmaps(vk::CommandBuffer cmd, vk::Image image,
	                     uint32_t width, uint32_t height, uint32_t mipLevels)
	{
		PostProcessContext::generateMipmaps(cmd, image, width, height, mipLevels);
	}
	void drawFullscreenTriangle(vk::CommandBuffer cmd, vk::RenderPass renderPass,
	                            vk::Framebuffer framebuffer, vk::Extent2D extent,
	                            int shaderType,
	                            vk::ImageView textureView, vk::Sampler sampler,
	                            const void* uboData, size_t uboSize,
	                            int blendMode,
	                            unsigned int shaderFlags = 0)
	{
		m_ctx.drawFullscreenTriangle(cmd, renderPass, framebuffer, extent, shaderType,
		                             textureView, sampler, uboData, uboSize, blendMode, shaderFlags);
	}
	void drawFullscreenTriangleMulti(vk::CommandBuffer cmd, vk::RenderPass renderPass,
	                                 vk::Framebuffer framebuffer, vk::Extent2D extent,
	                                 int shaderType,
	                                 const vk::ImageView* views, uint32_t viewCount,
	                                 const void* uboData, size_t uboSize)
	{
		m_ctx.drawFullscreenTriangleMulti(cmd, renderPass, framebuffer, extent, shaderType,
		                                  views, viewCount, uboData, uboSize);
	}

	RenderTarget m_sceneColor;      // RGBA16F HDR scene color
	RenderTarget m_sceneDepth;      // Depth buffer for scene
	RenderTarget m_sceneDepthCopy;  // Samplable copy of scene depth (for soft particles)
	RenderTarget m_sceneDepthBackup; // Scene depth parked across the cockpit render (transfer only)
	RenderTarget m_cockpitDepth;    // Cockpit depth from the last restoreSceneDepth(), the lightshaft mask
	bool m_cockpitDepthValid = false; // m_cockpitDepth holds this frame's cockpit
	bool m_cockpitDepthWritten = false; // m_cockpitDepth has been copied to since it was created
	RenderTarget m_sceneEffect;     // RGBA16F effect/composite (snapshot of scene color)

	// Scene render pass and framebuffer
	vk::RenderPass m_sceneRenderPass;       // loadOp=eClear (initial scene begin)
	vk::RenderPass m_sceneRenderPassLoad;   // loadOp=eLoad (resume after copy_effect_texture)
	vk::Framebuffer m_sceneFramebuffer;     // Shared by both scene render passes (compatible)

	// ---- Bloom (self-contained subsystem) ----
	VulkanBloom m_bloom;

	// ---- LDR / FXAA / post-effects / lightshafts (self-contained subsystem) ----
	VulkanLDR m_ldr;

	// ---- SMAA (self-contained subsystem, depends on VulkanLDR) ----
	VulkanSMAA m_smaa;

	// ---- Deferred G-buffer + MSAA (self-contained subsystem) ----
	VulkanDeferredGBuffer m_deferred;

	// ---- Deferred light accumulation (self-contained subsystem) ----
	VulkanDeferredLighting m_lighting;

	// ---- CORTAO screen-space ambient occlusion (self-contained subsystem) ----
	VulkanCortao m_cortao;

	// ---- Shadow map (cascaded VSM, self-contained subsystem) ----
	VulkanShadowMap m_shadow;

	// ---- Fog / volumetric nebula (self-contained subsystem) ----
	VulkanFog m_fog;
	VulkanMotionVectors m_motionVectors;
	VulkanBindlessDebug m_bindlessDebug;
	VulkanRtDebug m_rtDebug;
	VulkanPathTracing m_pathTracing;
	bool createVelocitySceneResources();
	bool m_velocityActive = false;
	vk::RenderPass m_velocitySceneRenderPass;
	vk::RenderPass m_velocitySceneRenderPassLoad;
	vk::Framebuffer m_velocitySceneFramebuffer;
	VulkanUpscaler m_upscaler;
	bool m_upscalerActive = false;
	// Bloom and tonemapping read from here, which is FSR's output while FSR runs
	const RenderTarget& postProcessInput() const { return m_upscalerActive ? m_upscaler.output() : m_sceneColor; }
	void setPostProcessInput(const RenderTarget& input);

	// ---- Distortion (ping-pong textures, self-contained subsystem) ----
	VulkanDistortion m_distortion;

	PostProcessContext m_ctx;

	bool m_initialized = false;
};

// Global post-processor access
VulkanPostProcessor* getPostProcessor();
void setPostProcessor(VulkanPostProcessor* pp);

// gr_screen function pointer implementations for post-processing
void vulkan_post_process_begin();
void vulkan_post_process_end();
void vulkan_post_process_save_zbuffer();
void vulkan_post_process_restore_zbuffer();
void vulkan_post_process_set_effect(const char* name, int value, const vec3d* rgb);
void vulkan_post_process_set_defaults();

/**
 * @brief Copy one image to another with automatic barrier management
 *
 * Handles pre-barriers (src→eTransferSrcOptimal, dst→eTransferDstOptimal),
 * the copy command, and post-barriers (eTransferSrc→srcNewLayout, eTransferDst→dstNewLayout).
 * Access masks and pipeline stages are derived from the layouts automatically.
 *
 * Skip rule: if srcNewLayout == eTransferSrcOptimal, the src post-barrier is skipped
 * (image stays in transfer source layout). Same for dst + eTransferDstOptimal.
 *
 * @param cmd         Active command buffer (must be outside a render pass)
 * @param src         Source image
 * @param srcOldLayout Current layout of source image
 * @param srcNewLayout Desired layout of source image after copy
 * @param dst         Destination image
 * @param dstOldLayout Current layout of destination image
 * @param dstNewLayout Desired layout of destination image after copy
 * @param extent      Copy region (width x height)
 * @param aspect      Image aspect (eColor or eDepth)
 * @param dstMipLevels Number of mip levels in dst subresource range (for pre-barrier)
 */
void copyImageToImage(
    vk::CommandBuffer cmd,
    vk::Image src, vk::ImageLayout srcOldLayout, vk::ImageLayout srcNewLayout,
    vk::Image dst, vk::ImageLayout dstOldLayout, vk::ImageLayout dstNewLayout,
    vk::Extent2D extent,
    vk::ImageAspectFlags aspect = vk::ImageAspectFlagBits::eColor,
    uint32_t dstMipLevels = 1);

} // namespace graphics::vulkan

