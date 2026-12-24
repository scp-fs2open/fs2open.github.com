#include "VulkanPostProcessing.h"

#include "VulkanBarrier.h"
#include "VulkanDeletionQueue.h"
#include "VulkanDescriptorManager.h"
#include "VulkanPipeline.h"
#include "VulkanState.h"
#include "gr_vulkan.h"

#include "graphics/matrix.h"
#include "render/3d.h"
#include "tracing/tracing.h"

namespace graphics::vulkan {

namespace {

// These values must match denoise.sdr
constexpr uint32_t WORKGROUP_SIZE = 8; // width and height
constexpr uint32_t BINDING_COUNT = 20;
constexpr uint32_t FIRST_IMAGE_BINDING = 4;
constexpr uint32_t GBUFFER_TEXTURES = 4;

constexpr std::array<int, 5> FILTER_STEPS = {1, 2, 4, 8, 16};

// Must match DenoiseData in denoise.sdr
struct DenoiseData {
	matrix4 viewToPreviousClip;
	vec4 rayForward;
	vec4 rayRight;
	vec4 rayUp;
	vec4 viewport;
	vec4 viewForward;
	float previousViewport[4];
	float jitter[2];
	float previousJitter[2];
	int width;
	int height;
	float pixelAngle;
	uint32_t useHistory;
};
static_assert(sizeof(DenoiseData) <= PostProcessContext::SCRATCH_UBO_SLOT_SIZE);

} // namespace

void VulkanDenoiser::shutdown()
{
	if (!m_ctx) {
		return;
	}
	for (auto& image : m_images) {
		m_ctx->destroyTarget(image);
	}
	for (auto& history : m_histories) {
		for (auto& image : history.images) {
			m_ctx->destroyTarget(image);
		}
		history = History();
	}
	m_pipelineLayout.reset();
	m_setLayout.reset();
	m_failed = false;
}

bool VulkanDenoiser::createLayouts()
{
	if (m_pipelineLayout) {
		return true;
	}

	std::array<vk::DescriptorSetLayoutBinding, BINDING_COUNT> bindings;
	for (uint32_t i = 0; i < BINDING_COUNT; ++i) {
		bindings[i].binding = i;
		bindings[i].descriptorType =
			i < FIRST_IMAGE_BINDING ? vk::DescriptorType::eCombinedImageSampler : vk::DescriptorType::eStorageImage;
		bindings[i].descriptorCount = 1;
		bindings[i].stageFlags = vk::ShaderStageFlagBits::eCompute;
	}
	bindings[0].descriptorType = vk::DescriptorType::eUniformBuffer;
	bindings[1].descriptorCount = GBUFFER_TEXTURES;

	vk::DescriptorSetLayoutCreateInfo setInfo;
	setInfo.bindingCount = BINDING_COUNT;
	setInfo.pBindings = bindings.data();

	try {
		m_setLayout = m_ctx->device.createDescriptorSetLayoutUnique(setInfo);

		const vk::PushConstantRange range(vk::ShaderStageFlagBits::eCompute, 0, sizeof(int));
		vk::PipelineLayoutCreateInfo layoutInfo;
		layoutInfo.setLayoutCount = 1;
		layoutInfo.pSetLayouts = &m_setLayout.get();
		layoutInfo.pushConstantRangeCount = 1;
		layoutInfo.pPushConstantRanges = &range;
		m_pipelineLayout = m_ctx->device.createPipelineLayoutUnique(layoutInfo);
	} catch (const vk::SystemError& e) {
		mprintf(("Vulkan: Failed to create the denoiser layouts: %s\n", e.what()));
		return false;
	}
	return true;
}

bool VulkanDenoiser::resizeImages(vk::CommandBuffer cmd, RenderTarget* images, size_t count)
{
	const vk::Extent2D extent = m_ctx->sceneExtent;
	for (size_t i = 0; i < count; ++i) {
		auto& image = images[i];
		if (image.view && image.width == extent.width && image.height == extent.height) {
			continue;
		}
		if (image.view) {
			getDeletionQueue()->queueImageView(image.view);
			getDeletionQueue()->queueImage(image.image, image.allocation);
			image = RenderTarget();
		}
		image.format = vk::Format::eR16G16B16A16Sfloat;
		image.width = extent.width;
		image.height = extent.height;
		if (!m_ctx->createImage(extent.width, extent.height, image.format, vk::ImageUsageFlagBits::eStorage,
				vk::ImageAspectFlagBits::eColor, image.image, image.view, image.allocation)) {
			return false;
		}
		// The images always have this layout
		ImageBarrier2 barrier;
		barrier.image = image.image;
		barrier.oldLayout = vk::ImageLayout::eUndefined;
		barrier.newLayout = vk::ImageLayout::eGeneral;
		barrier.dstStage = vk::PipelineStageFlagBits2::eComputeShader;
		barrier.dstAccess = vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite;
		cmdImageBarrier(cmd, barrier);
	}
	return true;
}

bool VulkanDenoiser::prepare(vk::CommandBuffer cmd)
{
	m_sets.fill(nullptr);
	if (m_failed || !m_gbuffer->velocityActive()) {
		return false;
	}
	auto& history = m_histories[getPathTracingView()];
	if (history.images[0].width != m_ctx->sceneExtent.width || history.images[0].height != m_ctx->sceneExtent.height) {
		history.valid = false;
	}
	if (!createLayouts() || !resizeImages(cmd, m_images.data(), m_images.size()) ||
			!resizeImages(cmd, history.images.data(), history.images.size())) {
		m_failed = true;
		return false;
	}
	m_temporalPipeline = getPipelineManager()->getComputePipeline(SDR_TYPE_DENOISE_TEMPORAL, 0, m_pipelineLayout.get());
	m_filterPipeline = getPipelineManager()->getComputePipeline(SDR_TYPE_DENOISE_FILTER, 0, m_pipelineLayout.get());
	if (!m_temporalPipeline || !m_filterPipeline) {
		return false;
	}
	for (auto& set : m_sets) {
		set = getDescriptorManager()->allocateFrameSet(m_setLayout.get());
		if (!set) {
			return false;
		}
	}
	return true;
}

void VulkanDenoiser::execute(vk::CommandBuffer cmd, const RtCamera& camera, float pixelAngle, vk::ImageView output)
{
	GR_DEBUG_SCOPE("Denoiser");
	TRACE_SCOPE(tracing::Denoiser);

	auto& history = m_histories[getPathTracingView()];
	DenoiseData data;
	data.rayForward = camera.forward;
	data.rayRight = camera.right;
	data.rayUp = camera.up;
	data.viewport = camera.viewport;
	const vec3d forward = getRtViewOrientation().vec.fvec;
	data.viewForward = {{{forward.xyz.x, forward.xyz.y, forward.xyz.z, 0.0f}}};
	data.width = static_cast<int>(m_ctx->sceneExtent.width);
	data.height = static_cast<int>(m_ctx->sceneExtent.height);
	data.pixelAngle = pixelAngle;

	const vk::Viewport viewport = getStateTracker()->getPixelViewport();
	data.jitter[0] = camera.viewport.xyzw.x - viewport.x;
	data.jitter[1] = camera.viewport.xyzw.y - viewport.y;
	memcpy(data.previousJitter, history.previousJitter.data(), sizeof(data.previousJitter));
	memcpy(history.previousJitter.data(), data.jitter, sizeof(data.jitter));

	matrix4 viewProj, previousViewProj, inverseView;
	gr_get_velocity_camera(&viewProj, &previousViewProj, data.previousViewport);
	const bool invertible = vm_inverse_matrix4(&inverseView, &getRtViewMatrix());
	if (invertible) {
		vm_matrix4_x_matrix4(&data.viewToPreviousClip, &previousViewProj, &inverseView);
	} else {
		vm_matrix4_set_identity(&data.viewToPreviousClip);
	}

	// The history must be that of the scene before this one for this eye, with the same camera path and the same viewport
	const uint32_t scene = gr_get_scene_camera_count();
	const uint32_t resets = gr_get_temporal_reset_count();
	const bool useHistory = history.valid && invertible && scene == history.lastScene + 1 &&
		resets == history.lastResets &&
		memcmp(history.lastViewport.data(), data.previousViewport, sizeof(data.previousViewport)) == 0;
	data.useHistory = useHistory ? 1 : 0;
	history.valid = true;
	history.lastScene = scene;
	history.lastResets = resets;
	memcpy(history.lastViewport.data(), data.previousViewport, sizeof(data.previousViewport));
	history.current = 1 - history.current;

	// Later draws of the scene continue to use the motion as an attachment
	ImageBarrier2 motionBarrier;
	motionBarrier.image = m_drawnMotion->image;
	motionBarrier.oldLayout = vk::ImageLayout::eColorAttachmentOptimal;
	motionBarrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
	motionBarrier.srcStage = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
	motionBarrier.srcAccess = vk::AccessFlagBits2::eColorAttachmentWrite;
	motionBarrier.dstStage = vk::PipelineStageFlagBits2::eComputeShader;
	motionBarrier.dstAccess = vk::AccessFlagBits2::eShaderSampledRead;
	cmdImageBarrier(cmd, motionBarrier);

	const uint32_t frame = getDescriptorManager()->getCurrentFrame();
	const vk::DescriptorBufferInfo uniformInfo(m_ctx->scratchRing.buffer(),
		m_ctx->scratchRing.alloc(frame, &data, sizeof(data)), sizeof(data));
	const auto sampled = [this](vk::ImageView view) {
		return vk::DescriptorImageInfo(m_ctx->linearSampler, view, vk::ImageLayout::eShaderReadOnlyOptimal);
	};
	const std::array<vk::DescriptorImageInfo, GBUFFER_TEXTURES> gbufferInfos = {sampled(m_sceneColor->view),
		sampled(m_gbuffer->positionView()), sampled(m_gbuffer->normalView()), sampled(m_gbuffer->specularView())};
	const vk::DescriptorImageInfo motionInfo = sampled(m_drawnMotion->view);
	const vk::DescriptorImageInfo compositeInfo = sampled(m_gbuffer->compositeView());

	const uint32_t current = history.current;
	const uint32_t previous = 1 - history.current;
	for (uint32_t pass = 0; pass < PASS_COUNT; ++pass) {
		// Pass 0 reads the noisy light. Each pass writes the image that the next pass reads.
		const uint32_t target = pass % 2 == 0 ? FILTER_A : FILTER_B;
		uint32_t source = NOISY;
		if (pass > 0) {
			source = target == FILTER_A ? FILTER_B : FILTER_A;
		}
		const std::array<vk::ImageView, BINDING_COUNT - FIRST_IMAGE_BINDING> views = {
			m_images[source].view,
			m_images[source + 1].view,
			m_images[target].view,
			m_images[target + 1].view,
			history.images[HISTORY_LIGHT + (previous * 2)].view,
			history.images[HISTORY_LIGHT + (previous * 2) + 1].view,
			history.images[HISTORY_LIGHT + (current * 2)].view,
			history.images[HISTORY_LIGHT + (current * 2) + 1].view,
			history.images[HISTORY_MOMENTS + previous].view,
			history.images[HISTORY_MOMENTS + current].view,
			history.images[HISTORY_GEOMETRY + previous].view,
			history.images[HISTORY_GEOMETRY + current].view,
			output,
			m_images[ESTIMATE].view,
			m_images[ESTIMATE + 1].view,
			m_images[FILTER_GUIDE].view,
		};
		std::array<vk::DescriptorImageInfo, views.size()> imageInfos;
		std::array<vk::WriteDescriptorSet, BINDING_COUNT> writes;
		writes[0] = {m_sets[pass], 0, 0, 1, vk::DescriptorType::eUniformBuffer, nullptr, &uniformInfo};
		writes[1] = {m_sets[pass], 1, 0, GBUFFER_TEXTURES, vk::DescriptorType::eCombinedImageSampler, gbufferInfos.data()};
		writes[2] = {m_sets[pass], 2, 0, 1, vk::DescriptorType::eCombinedImageSampler, &motionInfo};
		writes[3] = {m_sets[pass], 3, 0, 1, vk::DescriptorType::eCombinedImageSampler, &compositeInfo};
		for (uint32_t i = 0; i < views.size(); ++i) {
			imageInfos[i] = vk::DescriptorImageInfo(nullptr, views[i], vk::ImageLayout::eGeneral);
			writes[FIRST_IMAGE_BINDING + i] = {m_sets[pass], FIRST_IMAGE_BINDING + i, 0, 1,
				vk::DescriptorType::eStorageImage, &imageInfos[i]};
		}
		m_ctx->device.updateDescriptorSets(writes, nullptr);

		// For the path tracer, the pass before, and the frame before
		cmdMemoryBarrier(cmd,
			vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageWrite,
			vk::PipelineStageFlagBits2::eComputeShader,
			vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite);

		const int step = pass >= 1 && pass <= FILTER_STEPS.size() ? FILTER_STEPS[pass - 1] : 0;
		cmd.bindPipeline(vk::PipelineBindPoint::eCompute, pass == 0 ? m_temporalPipeline : m_filterPipeline);
		cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute, m_pipelineLayout.get(), 0, m_sets[pass], nullptr);
		cmd.pushConstants(m_pipelineLayout.get(), vk::ShaderStageFlagBits::eCompute, 0, sizeof(step), &step);
		cmd.dispatch((m_ctx->sceneExtent.width + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE,
			(m_ctx->sceneExtent.height + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE, 1);
	}
	static_assert(PASS_COUNT == FILTER_STEPS.size() + 2);

	std::swap(motionBarrier.oldLayout, motionBarrier.newLayout);
	motionBarrier.srcStage = vk::PipelineStageFlagBits2::eComputeShader;
	motionBarrier.srcAccess = {};
	motionBarrier.dstStage = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
	motionBarrier.dstAccess =
		vk::AccessFlagBits2::eColorAttachmentRead | vk::AccessFlagBits2::eColorAttachmentWrite;
	cmdImageBarrier(cmd, motionBarrier);
}

} // namespace graphics::vulkan
