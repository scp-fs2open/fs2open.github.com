#include "VulkanPostProcessing.h"

#include "VulkanBarrier.h"
#include "VulkanBindless.h"
#include "VulkanBuffer.h"
#include "VulkanDeletionQueue.h"
#include "VulkanDescriptorManager.h"
#include "VulkanPipeline.h"
#include "VulkanRaytracing.h"
#include "VulkanState.h"
#include "gr_vulkan.h"

#include "cmdline/cmdline.h"
#include "graphics/matrix.h"
#include "graphics/path_tracing.h"
#include "graphics/shadows.h"
#include "lighting/lighting.h"
#include "render/3d.h"

namespace graphics::vulkan {

namespace {

// These values must match rt-debug-c.sdr and light-test-c.sdr
constexpr uint32_t WORKGROUP_SIZE = 8; // width and height
constexpr int SOURCE_DIFFERENCE = 2;
constexpr int SOURCE_LIGHT = 3;
constexpr int SOURCE_LIGHT_SHADOWED = 4;
constexpr int SOURCE_BRDF = 5;
constexpr std::array<int, 6> LAST_CHANNEL = {5, 5, 5, 6, 6, 2}; // for each source
constexpr int FIRST_LIGHT_TYPE_CHANNEL = 3;
constexpr uint32_t CLASS_COUNT = 5;
constexpr uint32_t LIMIT_COUNT = 3;
constexpr std::array<const char*, 7> CHANNEL_NAMES = {
	"albedo", "normal", "specular", "emissive", "gloss", "ambient occlusion", "fresnel"};

constexpr std::array<const char*, 3> BRDF_MATERIAL_NAMES = {"plastic", "metal", "no Fresnel"};
constexpr uint32_t BRDF_BANDS = 16;
constexpr uint32_t FIRST_BRDF_COUNTER = 16;
constexpr double BRDF_FIXED_POINT = 4096.0;

constexpr uint32_t GBUFFER_TEXTURES = 6;
constexpr uint32_t COMPOSITE_TEXTURE = 5;
constexpr uint32_t FRAMES_PER_LOG = 60;
constexpr vk::DeviceSize COUNTER_REGION_SIZE = 1024; // a multiple of 256, the largest alignment that Vulkan permits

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

vec4 toVec4(const vec3d& v)
{
	vec4 out;
	out.xyzw.x = v.xyz.x;
	out.xyzw.y = v.xyz.y;
	out.xyzw.z = v.xyz.z;
	out.xyzw.w = 0.0f;
	return out;
}

int debugSource()
{
	return Cmdline_gr_rt_debug / 10;
}

int debugChannel()
{
	return Cmdline_gr_rt_debug % 10;
}

bool isLightSource(int source)
{
	return source == SOURCE_LIGHT || source == SOURCE_LIGHT_SHADOWED;
}

} // namespace

bool VulkanRtDebug::isModeValid()
{
	const int source = debugSource();
	const int channel = debugChannel();
	return source <= SOURCE_BRDF && channel >= 1 && channel <= LAST_CHANNEL[source];
}

LightTest getLightTest()
{
	LightTest test;
	// The cockpit has its own light pass, which the test does not see
	if (!VulkanRaytracingManager::isHitDataWanted() || Lighting_mode != lighting_mode::NORMAL) {
		return test;
	}
	if (isLightSource(debugSource())) {
		test.active = true;
		test.shadows = debugSource() == SOURCE_LIGHT_SHADOWED;
		test.onlyType = std::max(debugChannel() - FIRST_LIGHT_TYPE_CHANNEL, -1);
	} else if (path_tracing_active(PathTracingMode::Reference) && Path_tracing_settings.test == PathTracingTest::Direct) {
		test.active = true;
		test.shadows = true;
	}
	return test;
}

const matrix4& getRtViewMatrix()
{
	return Lighting_mode == lighting_mode::COCKPIT ? Shadow_view_matrix_render : gr_view_matrix;
}

matrix getRtViewOrientation()
{
	if (Lighting_mode != lighting_mode::COCKPIT) {
		return Eye_matrix;
	}
	// The rows of the matrix are the axes of the view, which looks along -z
	const auto& view = getRtViewMatrix().a1d;
	matrix orient;
	orient.vec.rvec = vm_vec_new(view[0], view[4], view[8]);
	orient.vec.uvec = vm_vec_new(view[1], view[5], view[9]);
	orient.vec.fvec = vm_vec_new(-view[2], -view[6], -view[10]);
	return orient;
}

RtCamera getRtCamera(const vk::Viewport& viewport)
{
	// The view space looks along -z. Elements 8 and 9 are not zero for an asymmetric (VR) frustum.
	const auto& proj = gr_projection_matrix.a1d;
	const matrix orient = getRtViewOrientation();
	vec3d forward, right, up;
	vm_vec_copy_scale(&right, &orient.vec.rvec, 1.0f / proj[0]);
	vm_vec_copy_scale(&up, &orient.vec.uvec, 1.0f / proj[5]);
	forward = orient.vec.fvec;
	vm_vec_scale_add2(&forward, &right, proj[8]);
	vm_vec_scale_add2(&forward, &up, proj[9]);

	RtCamera camera;
	camera.origin = toVec4(shadow_ray_params_deferred().view_origin);
	camera.forward = toVec4(forward);
	camera.right = toVec4(right);
	camera.up = toVec4(up);
	camera.viewport.xyzw = {viewport.x, viewport.y, viewport.width, viewport.height};
	return camera;
}

float getRtPixelAngle(const vk::Viewport& viewport)
{
	// The raster path uses sharper textures if the upscaler is active
	const float lodScale = std::exp2(getStateTracker()->getMaterialLodBias());
	return 2.0f * lodScale / std::abs(gr_projection_matrix.a1d[5] * viewport.height);
}

uint32_t getCameraRayCullMask()
{
	if (Lighting_mode == lighting_mode::COCKPIT) {
		return shadow_ray_params_deferred().cull_mask;
	}
	// ship_render() draws the ship of the viewer only in this mode
	return CAMERA_RAY_CULL_MASK | ((Viewer_mode & VM_TOPDOWN) != 0 ? TLAS_MASK_VIEWER_HULL : 0u);
}

vk::DescriptorBufferInfo uploadStorageData(gr_buffer_handle& buffer, const void* data, size_t bytes)
{
	const std::array<uint32_t, 4> none = {};
	if (bytes == 0) {
		data = none.data();
		bytes = sizeof(none);
	}

	auto* bufferMgr = getBufferManager();
	if (!buffer.isValid()) {
		buffer = bufferMgr->createBuffer(BufferType::Uniform, BufferUsageHint::Dynamic);
	}
	bufferMgr->updateBufferData(buffer, bytes, data);
	return {bufferMgr->getVkBuffer(buffer), bufferMgr->getFrameBaseOffset(buffer), bytes};
}

vk::DescriptorBufferInfo uploadRtLights(gr_buffer_handle& buffer, const SCP_vector<RtLight>& lights)
{
	const RtLight none;
	return lights.empty() ? uploadStorageData(buffer, &none, sizeof(none))
						  : uploadStorageData(buffer, lights.data(), lights.size() * sizeof(RtLight));
}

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
	if (m_counterMapped != nullptr) {
		m_ctx->memoryManager->unmapMemory(m_counterAllocation);
		m_counterMapped = nullptr;
	}
	if (m_counterBuffer) {
		m_ctx->device.destroyBuffer(m_counterBuffer);
		m_counterBuffer = nullptr;
	}
	if (m_counterAllocation.isValid()) {
		m_ctx->memoryManager->freeAllocation(m_counterAllocation);
	}
	if (m_lightBuffer.isValid()) {
		getBufferManager()->deleteBuffer(m_lightBuffer);
		m_lightBuffer = gr_buffer_handle::invalid();
	}
	m_totals = {};
	m_totalFrames = 0;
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

bool VulkanRtDebug::createCounters()
{
	static_assert(COUNTER_COUNT >= CLASS_COUNT * 2 + CHANNEL_NAMES.size() * LIMIT_COUNT);
	static_assert(COUNTER_COUNT >= FIRST_BRDF_COUNTER + BRDF_MATERIAL_NAMES.size() * BRDF_BANDS * 3);
	static_assert(COUNTER_COUNT * sizeof(uint32_t) <= COUNTER_REGION_SIZE);

	if (m_counterMapped != nullptr) {
		return true;
	}

	vk::BufferCreateInfo bufferInfo;
	bufferInfo.size = COUNTER_REGION_SIZE * MAX_FRAMES_IN_FLIGHT;
	bufferInfo.usage = vk::BufferUsageFlagBits::eStorageBuffer;
	try {
		m_counterBuffer = m_ctx->device.createBuffer(bufferInfo);
	} catch (const vk::SystemError& e) {
		mprintf(("Vulkan: Failed to create the ray tracing debug counters: %s\n", e.what()));
		return false;
	}
	if (!m_ctx->memoryManager->allocateBufferMemory(m_counterBuffer, MemoryUsage::GpuToCpu, m_counterAllocation)) {
		return false;
	}
	m_counterMapped = static_cast<uint8_t*>(m_ctx->memoryManager->mapMemory(m_counterAllocation));
	if (m_counterMapped == nullptr) {
		return false;
	}
	memset(m_counterMapped, 0, static_cast<size_t>(bufferInfo.size));
	m_ctx->memoryManager->flushMemory(m_counterAllocation, 0, VK_WHOLE_SIZE);
	return true;
}

// Reads the counters that this frame slot wrote before, and sets them to zero. The renderer waits for the fence of the
// slot at the start of the frame, so the GPU does not use the region now.
void VulkanRtDebug::collectCounters(uint32_t frame)
{
	const vk::DeviceSize offset = frame * COUNTER_REGION_SIZE;
	std::array<uint32_t, COUNTER_COUNT> values;
	m_ctx->memoryManager->invalidateMemory(m_counterAllocation, offset, COUNTER_REGION_SIZE);
	memcpy(values.data(), m_counterMapped + offset, sizeof(values));
	memset(m_counterMapped + offset, 0, sizeof(values));
	m_ctx->memoryManager->flushMemory(m_counterAllocation, offset, COUNTER_REGION_SIZE);

	const bool brdf = debugSource() == SOURCE_BRDF;
	uint64_t pixels = 0;
	for (uint32_t i = 0; i < COUNTER_COUNT; ++i) {
		if (brdf && i >= FIRST_BRDF_COUNTER && (i - FIRST_BRDF_COUNTER) % 3 == 2) {
			m_totals[i] = std::max<uint64_t>(m_totals[i], values[i]);
		} else {
			m_totals[i] += values[i];
		}
		pixels += i < CLASS_COUNT * 2 ? values[i] : 0;
	}
	if (pixels > 0 && ++m_totalFrames == FRAMES_PER_LOG) {
		logCounters();
		m_totals = {};
		m_totalFrames = 0;
	}
}

void VulkanRtDebug::logCounters()
{
	if (isLightSource(debugSource())) {
		logLightCounters();
	} else if (debugSource() == SOURCE_BRDF) {
		logBrdfCounters();
	} else {
		logSurfaceCounters();
	}
}

void VulkanRtDebug::logLightCounters()
{
	const double percent = 100.0 / static_cast<double>(std::max<uint64_t>(m_totals[1], 1));
	mprintf(("Light test, last frame: %d directional, %d point, %d tube, %d cone lights\n",
		m_lightCounts[0], m_lightCounts[1], m_lightCounts[2], m_lightCounts[3]));
	mprintf(("Light test: %.1f pixels for each frame, %.1f with light. Error above 1%%: %.4f%%, 3%%: %.4f%%, 10%%: %.4f%%\n",
		static_cast<double>(m_totals[0]) / m_totalFrames,
		static_cast<double>(m_totals[1]) / m_totalFrames,
		static_cast<double>(m_totals[2]) * percent,
		static_cast<double>(m_totals[3]) * percent,
		static_cast<double>(m_totals[4]) * percent));
}

void VulkanRtDebug::logBrdfCounters()
{
	const auto tiles = static_cast<double>(m_totals[0]) / static_cast<double>(BRDF_MATERIAL_NAMES.size() * BRDF_BANDS);
	for (uint32_t material = 0; material < BRDF_MATERIAL_NAMES.size(); ++material) {
		for (uint32_t band = 0; band < BRDF_BANDS; ++band) {
			const uint64_t* totals = &m_totals[FIRST_BRDF_COUNTER + (material * BRDF_BANDS + band) * 3];
			mprintf(("BRDF test, %s, roughness %.3f: BRDF sampling %.4f, uniform sampling %.4f, largest tile %.4f\n",
				BRDF_MATERIAL_NAMES[material], (band + 0.5f) / BRDF_BANDS,
				static_cast<double>(totals[0]) / tiles / BRDF_FIXED_POINT,
				static_cast<double>(totals[1]) / tiles / BRDF_FIXED_POINT,
				static_cast<double>(totals[2]) / BRDF_FIXED_POINT));
		}
	}
}

void VulkanRtDebug::logSurfaceCounters()
{
	const auto logClasses = [this](const char* name, uint32_t first) {
		mprintf(("Ray tracing comparison, %s pixels for each frame: %.1f empty, %.1f raster only, %.1f traced only, "
				 "%.1f different depth, %.1f match\n",
			name,
			static_cast<double>(m_totals[first]) / m_totalFrames,
			static_cast<double>(m_totals[first + 1]) / m_totalFrames,
			static_cast<double>(m_totals[first + 2]) / m_totalFrames,
			static_cast<double>(m_totals[first + 3]) / m_totalFrames,
			static_cast<double>(m_totals[first + 4]) / m_totalFrames));
	};
	logClasses("interior", 0);
	logClasses("edge", CLASS_COUNT);

	// The material counters include only the interior pixels with the same depth
	const double percent = 100.0 / static_cast<double>(std::max<uint64_t>(m_totals[CLASS_COUNT - 1], 1));
	for (uint32_t i = 0; i < CHANNEL_NAMES.size(); ++i) {
		const uint64_t* counts = &m_totals[CLASS_COUNT * 2 + i * LIMIT_COUNT];
		mprintf(("Ray tracing comparison, %s: %.3f%% above the low limit, %.3f%% medium, %.3f%% high\n",
			CHANNEL_NAMES[i],
			static_cast<double>(counts[0]) * percent,
			static_cast<double>(counts[1]) * percent,
			static_cast<double>(counts[2]) * percent));
	}
}

void VulkanRtDebug::execute(vk::CommandBuffer cmd, const SCP_vector<RtLight>* lights)
{
	// The cockpit has its own camera, so trace only for the main scene
	if (Cmdline_gr_rt_debug <= 0 || m_failed || Lighting_mode != lighting_mode::NORMAL) {
		return;
	}

	// Must be before the check of the records, because an invalid mode does not request them
	if (!isModeValid()) {
		mprintf(("Vulkan: %d is not a valid ray tracing debug mode\n", Cmdline_gr_rt_debug));
		m_failed = true;
		return;
	}

	const int source = debugSource();
	const int channel = debugChannel();
	if ((source >= SOURCE_LIGHT) != (lights != nullptr)) {
		return;
	}

	const auto* table = getBindlessTable();
	const auto* raytracing = getRaytracingManager();
	const vk::DescriptorBufferInfo records = raytracing ? raytracing->getHitRecords() : vk::DescriptorBufferInfo();
	if (!table || !records.buffer) {
		return;
	}
	if (!createLayouts() || !resizeOutput() || !createCounters()) {
		m_failed = true;
		return;
	}

	const vk::Pipeline pipeline = getPipelineManager()->getComputePipeline(
		lights ? SDR_TYPE_LIGHT_TEST : SDR_TYPE_RT_DEBUG, 0, m_pipelineLayout.get());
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
	data.source = source;
	data.channel = channel;
	data.pixelAngle = getRtPixelAngle(viewport);
	data.cullMask = getCameraRayCullMask();
	data.lightCount = lights ? static_cast<uint32_t>(lights->size()) : 0;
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
	const vk::DescriptorBufferInfo counterInfo(m_counterBuffer, frame * COUNTER_REGION_SIZE, COUNTER_REGION_SIZE);
	std::array<vk::DescriptorImageInfo, GBUFFER_TEXTURES> gbufferInfos;
	gbufferInfos.fill({m_ctx->linearSampler, m_sceneColor->view, vk::ImageLayout::eShaderReadOnlyOptimal});
	gbufferInfos[VulkanDeferredGBuffer::GBUF_ATT_POSITION].imageView = m_gbuffer->positionView();
	gbufferInfos[VulkanDeferredGBuffer::GBUF_ATT_NORMAL].imageView = m_gbuffer->normalView();
	gbufferInfos[VulkanDeferredGBuffer::GBUF_ATT_SPECULAR].imageView = m_gbuffer->specularView();
	gbufferInfos[VulkanDeferredGBuffer::GBUF_ATT_EMISSIVE].imageView = m_gbuffer->emissiveView();
	if (lights) {
		gbufferInfos[COMPOSITE_TEXTURE].imageView = m_gbuffer->compositeView();
	}
	static const SCP_vector<RtLight> no_lights;
	const vk::DescriptorBufferInfo lightInfo = uploadRtLights(m_lightBuffer, lights ? *lights : no_lights);
	m_lightCounts = {};
	for (const auto& l : lights ? *lights : no_lights) {
		++m_lightCounts[l.type];
	}
	const vk::AccelerationStructureKHR tlas = raytracing->getTlasForShaderBinding();
	const vk::WriteDescriptorSetAccelerationStructureKHR tlasInfo(1, &tlas);

	const std::array<vk::WriteDescriptorSet, 7> writes = {{
		{passSet, 0, 0, 1, vk::DescriptorType::eStorageImage, &imageInfo},
		{passSet, 1, 0, 1, vk::DescriptorType::eUniformBuffer, nullptr, &uniformInfo},
		{passSet, 2, 0, 1, vk::DescriptorType::eAccelerationStructureKHR, nullptr, nullptr, nullptr, &tlasInfo},
		{passSet, 3, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &records},
		{passSet, 4, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &counterInfo},
		{passSet, 5, 0, GBUFFER_TEXTURES, vk::DescriptorType::eCombinedImageSampler, gbufferInfos.data()},
		{passSet, 6, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &lightInfo},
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
