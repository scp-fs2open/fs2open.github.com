#include "VulkanPostProcessing.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "gr_vulkan.h"
#include "VulkanBarrier.h"
#include "VulkanRenderer.h"
#include "VulkanPipeline.h"
#include "VulkanDescriptorManager.h"
#include "VulkanTexture.h"
#include "VulkanDeletionQueue.h"
#include "graphics/2d.h"
#include "graphics/grinternal.h"
#include "graphics/lens_flare.h"
#include "graphics/util/uniform_structs.h"

namespace graphics::vulkan {

// ===== Physically-based lens flare pass =====

namespace {
// One slot for each flare source of each scene render in a frame. The limits of the sources are
// MAX_THRUSTER_SOURCES and MAX_BEAM_SOURCES in lens_flare.cpp.
constexpr uint32_t LENS_FLARE_UBO_SLOTS = 128;

// Convert a value from 0 to 1 to a 16-bit float
uint16_t unit_to_half(float value)
{
	if (value <= 0.0f) {
		return 0;
	}
	int exponent = 0;
	const float mantissa = std::frexp(value, &exponent); // 0.5 to 1
	const int biased = exponent + 14;
	if (biased <= 0) {
		return static_cast<uint16_t>(std::lround(std::ldexp(value, 24)));
	}
	// The rounding can carry into the exponent, and the result is then still correct
	return static_cast<uint16_t>((biased << 10) + std::lround((mantissa * 2.0f - 1.0f) * 1024.0f));
}
} // namespace

bool VulkanLensFlare::init(PostProcessContext& ctx, const RenderTarget& sceneColor)
{
	m_ctx = &ctx;
	m_sceneColor = &sceneColor;

	m_renderPass = m_ctx->createAdditiveRenderPass();
	if (!m_renderPass) {
		return false;
	}

	if (!createFramebuffer()) {
		shutdown();
		return false;
	}

	// lens_flare_data is larger than a slot of the shared scratch ring
	vk::DeviceSize slotSize = (sizeof(generic_data::lens_flare_data) + 255) & ~static_cast<vk::DeviceSize>(255);
	if (!m_ubo.init(m_ctx->device, m_ctx->memoryManager, LENS_FLARE_UBO_SLOTS, slotSize)) {
		nprintf(("vulkan", "VulkanLensFlare: Failed to create UBO ring!\n"));
		shutdown();
		return false;
	}

	m_initialized = true;
	nprintf(("vulkan", "VulkanLensFlare: Initialized\n"));
	return true;
}

bool VulkanLensFlare::createFramebuffer()
{
	vk::FramebufferCreateInfo fbInfo;
	fbInfo.renderPass = m_renderPass;
	fbInfo.attachmentCount = 1;
	fbInfo.pAttachments = &m_sceneColor->view;
	fbInfo.width = m_sceneColor->width;
	fbInfo.height = m_sceneColor->height;
	fbInfo.layers = 1;

	try {
		m_sceneColorFB = m_ctx->device.createFramebuffer(fbInfo);
	} catch (const vk::SystemError& e) {
		nprintf(("vulkan", "VulkanLensFlare: Failed to create framebuffer: %s\n", e.what()));
		return false;
	}
	return true;
}

bool VulkanLensFlare::resize()
{
	if (!m_initialized) {
		return true;
	}
	if (m_sceneColorFB) {
		m_ctx->device.destroyFramebuffer(m_sceneColorFB);
		m_sceneColorFB = nullptr;
	}
	return createFramebuffer();
}

void VulkanLensFlare::releaseTextures(bool deferred)
{
	auto* deletionQueue = deferred ? getDeletionQueue() : nullptr;

	auto release = [&](vk::Image& image, vk::ImageView& view, VulkanAllocation& alloc) {
		if (view) {
			if (deletionQueue) {
				deletionQueue->queueImageView(view);
			} else {
				m_ctx->device.destroyImageView(view);
			}
			view = nullptr;
		}
		if (image) {
			if (deletionQueue) {
				deletionQueue->queueImage(image, alloc);
			} else {
				m_ctx->device.destroyImage(image);
				m_ctx->memoryManager->freeAllocation(alloc);
			}
			image = nullptr;
			alloc = {};
		}
	};

	release(m_apertureImage, m_apertureView, m_apertureAlloc);
	release(m_starburstImage, m_starburstView, m_starburstAlloc);
}

// releaseTextures() keeps the generation, because the upload path already set the new one
void VulkanLensFlare::forgetTextures()
{
	releaseTextures(true);
	m_texGeneration = 0;
}

bool VulkanLensFlare::ensureTextures(int lensIdx)
{
	const auto* tex = graphics::lens_flare_textures_if_changed(lensIdx, m_texGeneration);
	if (tex == nullptr) {
		return static_cast<bool>(m_apertureView);
	}

	auto* texMgr = getTextureManager();
	if (texMgr == nullptr) {
		forgetTextures();
		return false;
	}

	// The outgoing textures may still be referenced by in-flight frames
	releaseTextures(true);

	if (!texMgr->createStaticTexture2D(tex->aperture_size, tex->aperture_size, vk::Format::eR8Unorm,
			tex->aperture.data(), tex->aperture.size(), "Lens flare aperture",
			m_apertureImage, m_apertureView, m_apertureAlloc)) {
		forgetTextures();
		return false;
	}

	// Linear filtering of a 32-bit float format is optional in Vulkan
	SCP_vector<uint16_t> starburst(tex->starburst.size());
	std::transform(tex->starburst.begin(), tex->starburst.end(), starburst.begin(), unit_to_half);
	if (!texMgr->createStaticTexture2D(tex->starburst_size, tex->starburst_size, vk::Format::eR16G16B16A16Sfloat,
			starburst.data(), starburst.size() * sizeof(uint16_t), "Lens flare starburst",
			m_starburstImage, m_starburstView, m_starburstAlloc)) {
		forgetTextures();
		return false;
	}

	return true;
}

void VulkanLensFlare::execute(vk::CommandBuffer cmd)
{
	if (!m_initialized) {
		return;
	}

	// Draw all that lens_flare_frame_update() published. The sun sprites are already dimmed for it.
	const auto& flareDraws = graphics::lens_flare_get_frame_draws();
	if (flareDraws.empty()) {
		return;
	}

	auto* pipelineMgr = getPipelineManager();
	auto* descriptorMgr = getDescriptorManager();
	if (pipelineMgr == nullptr || descriptorMgr == nullptr || !m_ubo.isValid()) {
		return;
	}

	// Uploaded before the render pass starts, since that path submits its own
	// command buffer and waits
	if (!ensureTextures(graphics::lens_flare_active_lens())) {
		return;
	}

	GR_DEBUG_SCOPE("Lens flare");

	// Instanced ghost-quad pipeline (corners from gl_VertexIndex, no vertex input)
	PipelineConfig config;
	config.shaderType = SDR_TYPE_LENS_FLARE;
	config.shaderFlags = 0;
	config.vertexLayoutHash = 0;
	config.primitiveType = PRIM_TYPE_TRISTRIP;
	config.depthMode = ZBUFFER_TYPE_NONE;
	config.blendMode = ALPHA_BLEND_ADDITIVE;
	config.cullEnabled = false;
	config.depthWriteEnabled = false;
	config.renderPass = m_renderPass;

	vertex_layout emptyLayout;
	vk::Pipeline pipeline = pipelineMgr->getPipeline(config, emptyLayout);
	if (!pipeline) {
		return;
	}

	// Target: eShaderReadOnlyOptimal (after the scene pass, or after the FSR dispatch) -> eColorAttachmentOptimal
	ImageBarrier2 barrier;
	barrier.image = m_sceneColor->image;
	barrier.oldLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
	barrier.newLayout = vk::ImageLayout::eColorAttachmentOptimal;
	barrier.srcStage = vk::PipelineStageFlagBits2::eFragmentShader;
	barrier.srcAccess = vk::AccessFlagBits2::eShaderRead;
	barrier.dstStage = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
	barrier.dstAccess = vk::AccessFlagBits2::eColorAttachmentRead | vk::AccessFlagBits2::eColorAttachmentWrite;
	cmdImageBarrier(cmd, barrier);

	vk::PipelineLayout pipelineLayout = pipelineMgr->getPipelineLayout();

	vk::RenderPassBeginInfo rpBegin;
	rpBegin.renderPass = m_renderPass;
	rpBegin.framebuffer = m_sceneColorFB;
	rpBegin.renderArea.offset = vk::Offset2D(0, 0);
	const vk::Extent2D extent(m_sceneColor->width, m_sceneColor->height);
	rpBegin.renderArea.extent = extent;

	cmd.beginRenderPass(rpBegin, vk::SubpassContents::eInline);
	cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline);

	// The negative height gives the Y-up NDC of OpenGL, as in the scene render
	vk::Viewport viewport;
	const auto& scene = graphics::lens_flare_get_frame_viewport();
	const auto targetW = static_cast<float>(extent.width);
	const auto targetH = static_cast<float>(extent.height);
	viewport.x = scene.x * targetW;
	viewport.y = (scene.y + scene.h) * targetH;
	viewport.width = scene.w * targetW;
	viewport.height = -scene.h * targetH;
	viewport.minDepth = 0.0f;
	viewport.maxDepth = 1.0f;
	cmd.setViewport(0, viewport);

	vk::Rect2D scissor;
	scissor.offset = vk::Offset2D(0, 0);
	scissor.extent = extent;
	cmd.setScissor(0, scissor);

	// Set 1: Material, the same for all sources
	DescriptorWriter writer;
	writer.reset(m_ctx->device, descriptorMgr->getFallbacks());

	vk::DescriptorSet materialSet = descriptorMgr->allocateFrameSet(DescriptorSetIndex::Material);
	Verify(materialSet);
	writer.writeSet(DescriptorSetIndex::Material, materialSet);
	{
		std::array<vk::DescriptorImageInfo, VulkanDescriptorManager::MAX_TEXTURE_BINDINGS> texArrayInfos;
		texArrayInfos.fill(descriptorMgr->getFallbacks().texture2D);
		texArrayInfos[0] = {m_ctx->linearSampler, m_apertureView, vk::ImageLayout::eShaderReadOnlyOptimal};
		texArrayInfos[1] = {m_ctx->linearSampler, m_starburstView, vk::ImageLayout::eShaderReadOnlyOptimal};
		writer.setImageArray(MaterialBinding::TextureArray, texArrayInfos);
	}

	// Set 2: PerDraw, one uniform block for each source
	const uint32_t frameIndex = descriptorMgr->getCurrentFrame();
	for (size_t i = 0; i < flareDraws.size(); i++) {
		if (m_ubo.cursor(frameIndex) >= m_ubo.slotsPerFrame()) {
			nprintf(("vulkan", "VulkanLensFlare: out of UBO slots, skipping %d flare draw(s)\n",
				static_cast<int>(flareDraws.size() - i)));
			break;
		}

		vk::DescriptorSet perDrawSet = descriptorMgr->allocateFrameSet(DescriptorSetIndex::PerDraw);
		Verify(perDrawSet);
		writer.writeSet(DescriptorSetIndex::PerDraw, perDrawSet);
		{
			vk::DeviceSize slotOffset = m_ubo.alloc(frameIndex, flareDraws[i].data,
				sizeof(generic_data::lens_flare_data));
			writer.setBuffer(PerDrawBinding::GenericData, {m_ubo.buffer(), slotOffset, m_ubo.slotSize()});
		}
		writer.flush();

		const vk::DescriptorSet sets[] = {materialSet, perDrawSet};
		writer.bindSets(cmd, pipelineLayout, DescriptorSetIndex::Material, sets);

		cmd.draw(4, flareDraws[i].instances, 0, 0);
	}

	cmd.endRenderPass();

	// Scene color is back in eShaderReadOnlyOptimal (render pass finalLayout),
	// exactly what the following bloom bright pass expects
}

void VulkanLensFlare::shutdown()
{
	if (m_ctx == nullptr) {
		return;
	}

	// VulkanPostProcessor::shutdown() waits for the device, so destroy the textures immediately
	releaseTextures(false);
	m_texGeneration = 0;

	m_ubo.shutdown();

	if (m_sceneColorFB) {
		m_ctx->device.destroyFramebuffer(m_sceneColorFB);
		m_sceneColorFB = nullptr;
	}
	if (m_renderPass) {
		m_ctx->device.destroyRenderPass(m_renderPass);
		m_renderPass = nullptr;
	}

	m_initialized = false;
}

} // namespace graphics::vulkan
