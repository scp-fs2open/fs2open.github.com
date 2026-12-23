#include "VulkanPostProcessing.h"

#include "VulkanBarrier.h"
#include "VulkanBindless.h"
#include "VulkanBuffer.h"
#include "VulkanDeletionQueue.h"
#include "VulkanDescriptorManager.h"
#include "VulkanPipeline.h"
#include "VulkanRaytracing.h"
#include "gr_vulkan.h"

#include "cmdline/cmdline.h"
#include "graphics/matrix.h"
#include "graphics/shadows.h"
#include "lighting/lighting.h"
#include "render/3d.h"

namespace graphics::vulkan {

namespace {

constexpr uint32_t WORKGROUP_SIZE = 8; // width and height, must match rt-debug-c.sdr

// Must match RtDebugData in rt-debug-c.sdr. The ray direction of a pixel is forward + ndc.x * right + ndc.y * up.
struct RtDebugData {
	vec4 origin; // relative to the TLAS origin
	vec4 forward;
	vec4 right;
	vec4 up;
	uint32_t width;
	uint32_t height;
	int mode;
	float pixelAngle; // cone angle of a pixel in radians
};
static_assert(sizeof(RtDebugData) <= PostProcessContext::SCRATCH_UBO_SLOT_SIZE);

vec4 toVec4(const vec3d& v)
{
	vec4 out;
	out.xyzw.x = v.xyz.x;
	out.xyzw.y = v.xyz.y;
	out.xyzw.z = v.xyz.z;
	out.xyzw.w = 0.0f;
	return out;
}

} // namespace

vk::ImageView VulkanRtDebug::outputView() const
{
	return m_outputFrame == getBufferManager()->getCurrentFrameNumber() ? m_output.view : vk::ImageView();
}

void VulkanRtDebug::shutdown()
{
	if (!m_ctx) {
		return;
	}
	m_ctx->destroyTarget(m_output);
	m_pipelineLayout.reset();
	m_setLayout.reset();
	m_outputFrame = UINT64_MAX;
	m_failed = false;
}

bool VulkanRtDebug::createLayouts()
{
	if (m_pipelineLayout) {
		return true;
	}

	const std::array<vk::DescriptorType, 4> types = {
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eUniformBuffer,
		vk::DescriptorType::eAccelerationStructureKHR,
		vk::DescriptorType::eStorageBuffer,
	};
	std::array<vk::DescriptorSetLayoutBinding, types.size()> bindings;
	for (uint32_t i = 0; i < bindings.size(); ++i) {
		bindings[i].binding = i;
		bindings[i].descriptorType = types[i];
		bindings[i].descriptorCount = 1;
		bindings[i].stageFlags = vk::ShaderStageFlagBits::eCompute;
	}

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

bool VulkanRtDebug::resizeOutput()
{
	const vk::Extent2D extent = m_ctx->sceneExtent;
	if (m_output.view && m_output.width == extent.width && m_output.height == extent.height) {
		return true;
	}

	if (m_output.view) {
		getDeletionQueue()->queueImageView(m_output.view);
		getDeletionQueue()->queueImage(m_output.image, m_output.allocation);
		m_output = RenderTarget();
	}

	m_output.format = vk::Format::eR16G16B16A16Sfloat;
	m_output.width = extent.width;
	m_output.height = extent.height;
	return m_ctx->createImage(extent.width, extent.height, m_output.format,
		vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled, vk::ImageAspectFlagBits::eColor,
		m_output.image, m_output.view, m_output.allocation);
}

void VulkanRtDebug::execute(vk::CommandBuffer cmd)
{
	// The cockpit has its own camera, so trace only for the main scene
	if (Cmdline_gr_rt_debug <= 0 || m_failed || Lighting_mode != lighting_mode::NORMAL) {
		return;
	}

	const auto* table = getBindlessTable();
	const auto* raytracing = getRaytracingManager();
	const vk::DescriptorBufferInfo records = raytracing ? raytracing->getHitRecords() : vk::DescriptorBufferInfo();
	if (!table || !records.buffer) {
		return;
	}
	if (!createLayouts() || !resizeOutput()) {
		m_failed = true;
		return;
	}

	const vk::Pipeline pipeline = getPipelineManager()->getComputePipeline(SDR_TYPE_RT_DEBUG, 0, m_pipelineLayout.get());
	if (!pipeline) {
		return;
	}

	GR_DEBUG_SCOPE("Ray tracing debug");

	// The view space looks along -z. Elements 8 and 9 are not zero for an asymmetric (VR) frustum.
	const auto& proj = gr_projection_matrix.a1d;
	vec3d origin, forward, right, up;
	vm_vec_sub(&origin, &Eye_position, &Shadow_rt_tlas_origin);
	vm_vec_copy_scale(&right, &Eye_matrix.vec.rvec, 1.0f / proj[0]);
	vm_vec_copy_scale(&up, &Eye_matrix.vec.uvec, 1.0f / proj[5]);
	forward = Eye_matrix.vec.fvec;
	vm_vec_scale_add2(&forward, &right, proj[8]);
	vm_vec_scale_add2(&forward, &up, proj[9]);

	RtDebugData data;
	data.origin = toVec4(origin);
	data.forward = toVec4(forward);
	data.right = toVec4(right);
	data.up = toVec4(up);
	data.width = m_output.width;
	data.height = m_output.height;
	data.mode = Cmdline_gr_rt_debug;
	data.pixelAngle = 2.0f / (std::abs(proj[5]) * static_cast<float>(m_output.height));

	auto* descriptorMgr = getDescriptorManager();
	const vk::DescriptorSet passSet = descriptorMgr->allocateFrameSet(m_setLayout.get());
	if (!passSet) {
		return;
	}

	const vk::DescriptorImageInfo imageInfo(nullptr, m_output.view, vk::ImageLayout::eGeneral);
	const vk::DescriptorBufferInfo uniformInfo(m_ctx->scratchRing.buffer(),
		m_ctx->scratchRing.alloc(descriptorMgr->getCurrentFrame(), &data, sizeof(data)), sizeof(data));
	const vk::AccelerationStructureKHR tlas = raytracing->getTlasForShaderBinding();
	const vk::WriteDescriptorSetAccelerationStructureKHR tlasInfo(1, &tlas);

	const std::array<vk::WriteDescriptorSet, 4> writes = {{
		{passSet, 0, 0, 1, vk::DescriptorType::eStorageImage, &imageInfo},
		{passSet, 1, 0, 1, vk::DescriptorType::eUniformBuffer, nullptr, &uniformInfo},
		{passSet, 2, 0, 1, vk::DescriptorType::eAccelerationStructureKHR, nullptr, nullptr, nullptr, &tlasInfo},
		{passSet, 3, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &records},
	}};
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

	m_outputFrame = getBufferManager()->getCurrentFrameNumber();
}

} // namespace graphics::vulkan
