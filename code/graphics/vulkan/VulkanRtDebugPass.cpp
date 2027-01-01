#include "VulkanRtDebugPass.h"

#include "VulkanBarrier.h"
#include "VulkanBindless.h"
#include "VulkanBuffer.h"
#include "VulkanDescriptorManager.h"
#include "VulkanPipeline.h"
#include "VulkanRaytracing.h"
#include "VulkanRtView.h"
#include "VulkanState.h"
#include "gr_vulkan.h"

#include "cmdline/cmdline.h"
#include "graphics/matrix.h"
#include "graphics/shadows.h"
#include "render/3d.h"

namespace graphics::vulkan {

namespace {

constexpr std::array<int, 6> LAST_CHANNEL = {5, 5, 5, 6, 6, 2}; // for each RtDebugSource
constexpr uint32_t WORKGROUP_SIZE = 8; // width and height. Must match the shaders.
constexpr uint32_t GBUFFER_TEXTURES = 6;
constexpr uint32_t COMPOSITE_TEXTURE = 5;
constexpr uint32_t FRAMES_PER_LOG = 60;

// Must match RtDebugData in rt-debug.sdr. The ray direction of a pixel is forward + ndc.x * right + ndc.y * up.
struct RtDebugData {
	vec4 origin; // relative to the TLAS origin
	vec4 forward;
	vec4 right;
	vec4 up;
	vec4 view_right; // unit vectors
	vec4 view_up;
	vec4 view_forward;
	vec4 viewport;
	uint32_t width;
	uint32_t height;
	int source;
	int channel;
	float pixelAngle; // cone angle of a pixel in radians
	uint32_t cullMask;
	uint32_t lightCount;
	uint32_t shadowCullMask;
	float shadowBiasMin;
	float shadowBiasMax;
	uint32_t frameIndex;
};
static_assert(sizeof(RtDebugData) <= PostProcessContext::SCRATCH_UBO_SLOT_SIZE);

} // namespace

RtDebugSource getRtDebugSource()
{
	return static_cast<RtDebugSource>(Cmdline_gr_rt_debug / 10);
}

int getRtDebugChannel()
{
	return Cmdline_gr_rt_debug % 10;
}

bool isRtDebugModeValid()
{
	const auto source = static_cast<size_t>(getRtDebugSource());
	return Cmdline_gr_rt_debug > 0 && source < LAST_CHANNEL.size() && getRtDebugChannel() >= 1 &&
		getRtDebugChannel() <= LAST_CHANNEL[source];
}

vk::ImageView VulkanRtDebugPass::outputView() const
{
	return m_outputFrame == getBufferManager()->getCurrentFrameNumber() ? m_output.view : vk::ImageView();
}

void VulkanRtDebugPass::shutdown()
{
	if (!m_ctx) {
		return;
	}
	m_ctx->destroyTarget(m_output);
	m_counters.destroy(*m_ctx);
	m_totals = {};
	m_pipelineLayout.reset();
	m_setLayout.reset();
	m_outputFrame = UINT64_MAX;
	m_failed = false;
}

bool VulkanRtDebugPass::createResources()
{
	return createLayouts() &&
		m_ctx->resizeTarget(m_output, m_ctx->sceneExtent, vk::Format::eR16G16B16A16Sfloat,
			vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled) &&
		m_counters.create(*m_ctx, COUNTER_COUNT, MAX_FRAMES_IN_FLIGHT);
}

bool VulkanRtDebugPass::createLayouts()
{
	if (m_pipelineLayout) {
		return true;
	}

	const std::array<vk::DescriptorType, 7> types = {
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eUniformBuffer,
		vk::DescriptorType::eAccelerationStructureKHR,
		vk::DescriptorType::eStorageBuffer,
		vk::DescriptorType::eStorageBuffer,
		vk::DescriptorType::eCombinedImageSampler,
		vk::DescriptorType::eStorageBuffer,
	};
	std::array<vk::DescriptorSetLayoutBinding, types.size()> bindings;
	for (uint32_t i = 0; i < bindings.size(); ++i) {
		bindings[i].binding = i;
		bindings[i].descriptorType = types[i];
		bindings[i].descriptorCount = 1;
		bindings[i].stageFlags = vk::ShaderStageFlagBits::eCompute;
	}
	bindings[5].descriptorCount = GBUFFER_TEXTURES;

	vk::DescriptorSetLayoutCreateInfo setInfo;
	setInfo.bindingCount = static_cast<uint32_t>(bindings.size());
	setInfo.pBindings = bindings.data();

	try {
		m_setLayout = m_ctx->device.createDescriptorSetLayoutUnique(setInfo);

		const std::array<vk::DescriptorSetLayout, 2> sets = {getBindlessTable()->setLayout(), m_setLayout.get()};
		vk::PipelineLayoutCreateInfo layoutInfo;
		layoutInfo.setLayoutCount = static_cast<uint32_t>(sets.size());
		layoutInfo.pSetLayouts = sets.data();
		m_pipelineLayout = m_ctx->device.createPipelineLayoutUnique(layoutInfo);
	} catch (const vk::SystemError& e) {
		mprintf(("Vulkan: Failed to create the ray tracing debug layouts: %s\n", e.what()));
		return false;
	}
	return true;
}

// Adds the counters that this frame slot wrote before to the totals
void VulkanRtDebugPass::collectCounters(uint32_t frame)
{
	std::array<uint32_t, COUNTER_COUNT> values;
	m_counters.collect(*m_ctx, frame, values.data());

	bool drawn = false;
	for (uint32_t i = 0; i < COUNTER_COUNT; ++i) {
		auto& total = m_totals.counters[i];
		total = isMaximum(i) ? std::max<uint64_t>(total, values[i]) : total + values[i];
		drawn = drawn || values[i] > 0;
	}
	if (drawn && ++m_totals.frames == FRAMES_PER_LOG) {
		logCounters(m_totals);
		m_totals = {};
	}
}

void VulkanRtDebugPass::draw(vk::CommandBuffer cmd, shader_type shader, const Lights* lights)
{
	const auto* table = getBindlessTable();
	const auto* raytracing = getRaytracingManager();
	const vk::DescriptorBufferInfo records = raytracing ? raytracing->getHitRecords() : vk::DescriptorBufferInfo();
	if (m_failed || !table || !records.buffer) {
		return;
	}
	if (!createResources()) {
		m_failed = true;
		return;
	}
	const vk::Pipeline pipeline = getPipelineManager()->getComputePipeline(shader, 0, m_pipelineLayout.get());
	if (!pipeline) {
		return;
	}

	GR_DEBUG_SCOPE("Ray tracing debug");

	const vk::Viewport viewport = getStateTracker()->getJitteredViewport();
	const RtCamera camera = getRtCamera(viewport);

	RtDebugData data;
	data.origin = camera.origin;
	data.forward = camera.forward;
	data.right = camera.right;
	data.up = camera.up;
	data.view_right = toVec4(Eye_matrix.vec.rvec);
	data.view_up = toVec4(Eye_matrix.vec.uvec);
	data.view_forward = toVec4(Eye_matrix.vec.fvec);
	data.viewport = camera.viewport;
	data.width = m_output.width;
	data.height = m_output.height;
	data.source = static_cast<int>(getRtDebugSource());
	data.channel = getRtDebugChannel();
	data.pixelAngle = getRtPixelAngle(viewport);
	data.cullMask = getCameraRayCullMask();
	data.lightCount = lights ? lights->count : 0;
	data.shadowCullMask = SHADOW_RAY_CULL_MASK_EXCLUDE_VIEWER_HULL; // the mask of the main scene
	data.shadowBiasMin = Rt_shadow_bias_min;
	data.shadowBiasMax = Rt_shadow_bias_max;
	data.frameIndex = static_cast<uint32_t>(getBufferManager()->getCurrentFrameNumber());

	auto* descriptorMgr = getDescriptorManager();
	const vk::DescriptorSet passSet = descriptorMgr->allocateFrameSet(m_setLayout.get());
	if (!passSet) {
		return;
	}

	const uint32_t frame = descriptorMgr->getCurrentFrame();
	const uint64_t frameNumber = getBufferManager()->getCurrentFrameNumber();
	if (m_outputFrame != frameNumber) { // VR has two views in each frame
		collectCounters(frame);
	}

	const vk::DescriptorImageInfo imageInfo(nullptr, m_output.view, vk::ImageLayout::eGeneral);
	const vk::DescriptorBufferInfo uniformInfo(m_ctx->scratchRing.buffer(),
		m_ctx->scratchRing.alloc(frame, &data, sizeof(data)), sizeof(data));
	const vk::DescriptorBufferInfo counterInfo = m_counters.getRegion(frame);
	std::array<vk::DescriptorImageInfo, GBUFFER_TEXTURES> gbufferInfos;
	gbufferInfos.fill({m_ctx->linearSampler, m_sceneColor->view, vk::ImageLayout::eShaderReadOnlyOptimal});
	gbufferInfos[VulkanDeferredGBuffer::GBUF_ATT_POSITION].imageView = m_gbuffer->positionView();
	gbufferInfos[VulkanDeferredGBuffer::GBUF_ATT_NORMAL].imageView = m_gbuffer->normalView();
	gbufferInfos[VulkanDeferredGBuffer::GBUF_ATT_SPECULAR].imageView = m_gbuffer->specularView();
	gbufferInfos[VulkanDeferredGBuffer::GBUF_ATT_EMISSIVE].imageView = m_gbuffer->emissiveView();
	if (lights) {
		gbufferInfos[COMPOSITE_TEXTURE].imageView = m_gbuffer->compositeView();
	}
	const vk::AccelerationStructureKHR tlas = raytracing->getTlasForShaderBinding();
	const vk::WriteDescriptorSetAccelerationStructureKHR tlasInfo(1, &tlas);

	SCP_vector<vk::WriteDescriptorSet> writes = {
		{passSet, 0, 0, 1, vk::DescriptorType::eStorageImage, &imageInfo},
		{passSet, 1, 0, 1, vk::DescriptorType::eUniformBuffer, nullptr, &uniformInfo},
		{passSet, 2, 0, 1, vk::DescriptorType::eAccelerationStructureKHR, nullptr, nullptr, nullptr, &tlasInfo},
		{passSet, 3, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &records},
		{passSet, 4, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &counterInfo},
		{passSet, 5, 0, GBUFFER_TEXTURES, vk::DescriptorType::eCombinedImageSampler, gbufferInfos.data()},
	};
	if (lights) {
		writes.emplace_back(passSet, 6, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &lights->buffer);
	}
	m_ctx->device.updateDescriptorSets(writes, nullptr);

	// The final blit of the last frame, or of the other VR eye, can still read the image
	ImageBarrier2 barrier;
	barrier.image = m_output.image;
	barrier.oldLayout = vk::ImageLayout::eUndefined;
	barrier.newLayout = vk::ImageLayout::eGeneral;
	barrier.srcStage = vk::PipelineStageFlagBits2::eFragmentShader;
	barrier.dstStage = vk::PipelineStageFlagBits2::eComputeShader;
	barrier.dstAccess = vk::AccessFlagBits2::eShaderStorageWrite;
	cmdImageBarrier(cmd, barrier);

	// The G-buffer pass ended before this function. The dependency of the light pass ends at the fragment stage.
	cmdMemoryBarrier(cmd,
		vk::PipelineStageFlagBits2::eColorAttachmentOutput | vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eColorAttachmentWrite,
		vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderSampledRead);

	const std::array<vk::DescriptorSet, 2> sets = {table->set(), passSet};
	cmd.bindPipeline(vk::PipelineBindPoint::eCompute, pipeline);
	cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute, m_pipelineLayout.get(), VulkanBindlessTable::SET_INDEX,
		sets, nullptr);
	cmd.dispatch((m_output.width + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE,
		(m_output.height + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE, 1);

	barrier.oldLayout = vk::ImageLayout::eGeneral;
	barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
	barrier.srcStage = vk::PipelineStageFlagBits2::eComputeShader;
	barrier.srcAccess = vk::AccessFlagBits2::eShaderStorageWrite;
	barrier.dstStage = vk::PipelineStageFlagBits2::eFragmentShader;
	barrier.dstAccess = vk::AccessFlagBits2::eShaderSampledRead;
	cmdImageBarrier(cmd, barrier);

	// For the other VR view and for collectCounters()
	cmdMemoryBarrier(cmd,
		vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageWrite,
		vk::PipelineStageFlagBits2::eComputeShader | vk::PipelineStageFlagBits2::eHost,
		vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite | vk::AccessFlagBits2::eHostRead);
	// The next passes change the layout of the G-buffer images
	cmdMemoryBarrier(cmd,
		vk::PipelineStageFlagBits2::eComputeShader, {},
		vk::PipelineStageFlagBits2::eAllTransfer | vk::PipelineStageFlagBits2::eColorAttachmentOutput |
			vk::PipelineStageFlagBits2::eFragmentShader, {});

	m_outputFrame = frameNumber;
}

} // namespace graphics::vulkan
