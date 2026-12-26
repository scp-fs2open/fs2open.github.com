#include "VulkanPostProcessing.h"

#include "VulkanBarrier.h"
#include "VulkanBindless.h"
#include "VulkanBuffer.h"
#include "VulkanDeletionQueue.h"
#include "VulkanDescriptorManager.h"
#include "VulkanLightGrid.h"
#include "VulkanPipeline.h"
#include "VulkanRaytracing.h"
#include "VulkanState.h"
#include "VulkanTexture.h"
#include "gr_vulkan.h"

#include "bmpman/bmpman.h"
#include "graphics/light.h"
#include "graphics/matrix.h"
#include "graphics/openxr.h"
#include "graphics/path_tracing.h"
#include "graphics/shadows.h"
#include "lighting/lighting.h"
#include "parse/encrypt.h"
#include "render/3d.h"
#include "starfield/starfield.h"
#include "tracing/tracing.h"

namespace graphics::vulkan {

namespace {

// These values must match path-tracing-pass.sdr
constexpr uint32_t WORKGROUP_SIZE = 8; // width and height
constexpr double LIGHT_FIXED_POINT = 1024.0;
constexpr double DIFFERENCE_FIXED_POINT = 1048576.0;

constexpr uint32_t MAX_ACCUMULATED_SAMPLES = 1 << 16;    // The precision of the sum limits this
// Images with fewer frames are usual during a movement, so do not log them
constexpr uint32_t MIN_LOGGED_FRAMES = 8;
constexpr uint32_t GBUFFER_TEXTURES = 4;
constexpr vk::DeviceSize COUNTER_REGION_SIZE = 256;      // the largest alignment that Vulkan permits
constexpr std::array<const char*, 7> KEY_NAMES = {"camera", "lights", "objects", "materials", "environment",
	"ambient light", "settings"};

// Must match PathTracingData in path-tracing-pass.sdr
struct PathTracingData {
	RtCamera camera;
	vec4 ambientLight;
	vec4 viewForward;
	uint32_t width;
	uint32_t height;
	float pixelAngle;
	uint32_t cullMask;
	uint32_t shadowCullMask;
	uint32_t lightCount;
	uint32_t firstSample;
	uint32_t sampleCount;
	uint32_t maxBounces;
	uint32_t test;
	uint32_t useEnvironment;
	uint32_t useGlowMaps;
	float shadowBiasMin;
	float shadowBiasMax;
	uint32_t denoise;
	uint32_t previousLightCount;
	uint32_t directionalCount;
	uint32_t previousDirectionalCount;
	uint32_t gridLightsOutside;
	float gridCellSize;
	vec4 gridOrigin;
	std::array<uint32_t, 4> gridSize;
};
static_assert(sizeof(PathTracingData) <= PostProcessContext::SCRATCH_UBO_SLOT_SIZE);

template <typename T>
uint32_t hashValues(const SCP_vector<T>& values)
{
	return values.empty() ? 0 : hash_fnv1a(values.data(), values.size() * sizeof(T));
}

bool isPowerOfTwo(uint32_t value)
{
	return value != 0 && (value & (value - 1)) == 0;
}

uint32_t countDirectionalLights(const SCP_vector<RtLight>& lights)
{
	return static_cast<uint32_t>(std::count_if(lights.begin(), lights.end(),
		[](const RtLight& light) { return light.type == LT_DIRECTIONAL; }));
}

// Whether light-bounce-c.sdr runs after direct-light-c.sdr. Must match hasBouncePass() in direct-light.sdr.
bool hasBouncePass()
{
	return Path_tracing_settings.mode == PathTracingMode::GlobalIllumination ||
		(Path_tracing_settings.mode == PathTracingMode::DirectLight &&
			Path_tracing_settings.test == PathTracingTest::AllLights);
}

} // namespace

uint32_t getPathTracingView()
{
	return (static_cast<uint32_t>(openxr_get_current_eye()) * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES)) +
		static_cast<uint32_t>(Lighting_mode);
}

void VulkanPathTracing::shutdown()
{
	if (!m_ctx) {
		return;
	}

	m_denoiser.shutdown();
	for (auto& view : m_views) {
		m_ctx->destroyTarget(view.accumulation);
		view = View();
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
	for (auto* buffer : {&m_lightBuffer, &m_gridBuffer}) {
		if (buffer->isValid()) {
			getBufferManager()->deleteBuffer(*buffer);
			*buffer = gr_buffer_handle::invalid();
		}
	}
	m_pipelineLayout.reset();
	m_setLayout.reset();
	m_failed = false;
}

bool VulkanPathTracing::createLayouts()
{
	if (m_pipelineLayout) {
		return true;
	}

	const std::array<vk::DescriptorType, 16> types = {
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eUniformBuffer,
		vk::DescriptorType::eAccelerationStructureKHR,
		vk::DescriptorType::eStorageBuffer,
		vk::DescriptorType::eStorageBuffer,
		vk::DescriptorType::eCombinedImageSampler,
		vk::DescriptorType::eCombinedImageSampler,
		vk::DescriptorType::eCombinedImageSampler,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageBuffer,
		vk::DescriptorType::eCombinedImageSampler,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageBuffer,
	};
	std::array<vk::DescriptorSetLayoutBinding, types.size()> bindings;
	for (uint32_t i = 0; i < bindings.size(); ++i) {
		bindings[i].binding = i;
		bindings[i].descriptorType = types[i];
		bindings[i].descriptorCount = 1;
		bindings[i].stageFlags = vk::ShaderStageFlagBits::eCompute;
	}
	bindings[10].descriptorCount = GBUFFER_TEXTURES;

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
		mprintf(("Vulkan: Failed to create the path tracing layouts: %s\n", e.what()));
		return false;
	}
	return true;
}

bool VulkanPathTracing::createTarget(vk::CommandBuffer cmd, RenderTarget& target, vk::Format format)
{
	const vk::Extent2D extent = m_ctx->sceneExtent;
	if (target.view && target.width == extent.width && target.height == extent.height) {
		return true;
	}

	if (target.view) {
		getDeletionQueue()->queueImageView(target.view);
		getDeletionQueue()->queueImage(target.image, target.allocation);
		target = RenderTarget();
	}
	target.format = format;
	target.width = extent.width;
	target.height = extent.height;
	if (!m_ctx->createImage(extent.width, extent.height, format,
			vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eTransferSrc, vk::ImageAspectFlagBits::eColor,
			target.image, target.view, target.allocation)) {
		return false;
	}
	// The images always have this layout, except during the copy
	ImageBarrier2 barrier;
	barrier.image = target.image;
	barrier.oldLayout = vk::ImageLayout::eUndefined;
	barrier.newLayout = vk::ImageLayout::eGeneral;
	barrier.dstStage = vk::PipelineStageFlagBits2::eComputeShader;
	barrier.dstAccess = vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite;
	cmdImageBarrier(cmd, barrier);
	return true;
}

bool VulkanPathTracing::resizeTargets(vk::CommandBuffer cmd, bool accumulate)
{
	const vk::Extent2D extent = m_ctx->sceneExtent;
	const uint32_t current = getPathTracingView();
	for (uint32_t i = 0; i < m_views.size(); ++i) {
		auto& view = m_views[i];
		if (view.accumulation.width != extent.width || view.accumulation.height != extent.height) {
			view.samples = 0;
		}
		const bool wanted = i == 0 || (i == current && accumulate);
		if (wanted && !createTarget(cmd, view.accumulation, vk::Format::eR32G32B32A32Sfloat)) {
			return false;
		}
	}
	return createTarget(cmd, m_output, vk::Format::eR16G16B16A16Sfloat);
}

bool VulkanPathTracing::createCounters()
{
	if (m_counterMapped != nullptr) {
		return true;
	}

	vk::BufferCreateInfo bufferInfo;
	bufferInfo.size = COUNTER_REGION_SIZE * COUNTER_REGIONS;
	bufferInfo.usage = vk::BufferUsageFlagBits::eStorageBuffer;
	try {
		m_counterBuffer = m_ctx->device.createBuffer(bufferInfo);
	} catch (const vk::SystemError& e) {
		mprintf(("Vulkan: Failed to create the path tracing counters: %s\n", e.what()));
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
void VulkanPathTracing::collectCounters(uint32_t region)
{
	auto& view = m_views[getPathTracingView()];
	const vk::DeviceSize offset = region * COUNTER_REGION_SIZE;
	std::array<uint32_t, COUNTER_COUNT> values;
	m_ctx->memoryManager->invalidateMemory(m_counterAllocation, offset, COUNTER_REGION_SIZE);
	memcpy(values.data(), m_counterMapped + offset, sizeof(values));
	memset(m_counterMapped + offset, 0, sizeof(values));
	m_ctx->memoryManager->flushMemory(m_counterAllocation, offset, COUNTER_REGION_SIZE);

	const uint32_t samples = m_frameSamples[region];
	m_frameSamples[region] = 0;
	const bool firstNotFinite = view.notFinite == 0 && values[1] != 0;
	view.notFinite += values[1];
	if (values[0] == 0 || !(isPowerOfTwo(samples) || firstNotFinite)) {
		return;
	}

	const auto surfaces = static_cast<double>(values[0]);
	const auto sum = [&values](size_t index) {
		return static_cast<double>(values[index]) + static_cast<double>(values[index + 1]) * 4294967296.0;
	};
	mprintf(("Path tracing%s: %u samples, %u surface pixels, mean light %.5f, difference of the half images %.5f, "
			 "%u samples not finite\n",
		Lighting_mode == lighting_mode::COCKPIT ? " (cockpit)" : "", samples, values[0],
		sum(2) / LIGHT_FIXED_POINT / surfaces,
		std::sqrt(sum(4) / DIFFERENCE_FIXED_POINT / surfaces),
		view.notFinite));

	if (Path_tracing_settings.mode != PathTracingMode::Reference) {
		return;
	}
	if (Path_tracing_settings.test == PathTracingTest::Furnace || Path_tracing_settings.test == PathTracingTest::Direct) {
		const double percent = 100.0 / std::max<double>(values[6], 1.0);
		mprintf(("Path tracing test: %u pixels with light. Error above 1%%: %.4f%%, 3%%: %.4f%%, 10%%: %.4f%%\n",
			values[6], values[7] * percent, values[8] * percent, values[9] * percent));
	}
}

// Starts a new image if a part of the scene is different from that of the last frame
void VulkanPathTracing::updateKey(const RtCamera& camera, const SCP_vector<RtLight>& lights, const vec3d& ambient,
	bool environment)
{
	const auto* raytracing = getRaytracingManager();
	const auto& settings = Path_tracing_settings;
	auto& view = m_views[getPathTracingView()];

	// The scene data is relative to the camera, so also use the camera position in the world
	std::array<float, sizeof(RtCamera) / sizeof(float) + 3> cameraValues;
	memcpy(cameraValues.data(), &camera, sizeof(camera));
	memcpy(cameraValues.data() + sizeof(RtCamera) / sizeof(float), &Eye_position, sizeof(vec3d));

	const std::array<uint32_t, 3> environmentValues = {environment ? 1u : 0u, static_cast<uint32_t>(ENVMAP),
		Environment_map_generation};
	const std::array<int, 7> settingValues = {static_cast<int>(settings.mode), settings.light_rays, settings.bounces,
		settings.gi_bounces,
		settings.environment ? 1 : 0, settings.glow_maps ? 1 : 0, static_cast<int>(settings.test)};

	const decltype(view.key) key = {hash_fnv1a(cameraValues.data(), sizeof(cameraValues)),
		hashValues(lights),
		raytracing->getInstanceHash(),
		raytracing->getRecordHash(),
		hash_fnv1a(environmentValues.data(), sizeof(environmentValues)),
		hash_fnv1a(&ambient, sizeof(ambient)),
		hash_fnv1a(settingValues.data(), sizeof(settingValues))};
	if (key == view.key) {
		return;
	}

	if (view.frames >= MIN_LOGGED_FRAMES) {
		SCP_string reasons;
		for (size_t i = 0; i < key.size(); ++i) {
			if (key[i] != view.key[i]) {
				reasons += reasons.empty() ? "" : ", ";
				reasons += KEY_NAMES[i];
			}
		}
		mprintf(("Path tracing: New image after %u samples. Changed: %s\n", view.samples, reasons.c_str()));
	}
	view.key = key;
	view.samples = 0;
	view.frames = 0;
	view.notFinite = 0;
}

RasterLight VulkanPathTracing::prepare(vk::CommandBuffer cmd)
{
	m_passSet = nullptr;
	m_denoise = false;

	if (!path_tracing_active() || m_failed) {
		return RasterLight::All;
	}
	const bool direct = Path_tracing_settings.mode != PathTracingMode::Reference;
	// The rays of the reference start at the camera, so in the cockpit pass they would trace the main scene again. A mod can
	// stop the shadows of the cockpit, and rays then cannot hit the cockpit.
	if (Lighting_mode == lighting_mode::COCKPIT && (!direct || Shadow_disable_overrides.disable_cockpit)) {
		return RasterLight::All;
	}
	// The light test needs the raster lights
	if (direct && getLightTest().active) {
		return RasterLight::All;
	}
	if (!getRaytracingManager()->getHitRecords().buffer) {
		return RasterLight::All;
	}
	const bool accumulate = !direct || Path_tracing_settings.test != PathTracingTest::None;
	if (!createLayouts() || !resizeTargets(cmd, accumulate) || !createCounters()) {
		m_failed = true;
		return RasterLight::All;
	}

	m_pipeline = getPipelineManager()->getComputePipeline(direct ? SDR_TYPE_DIRECT_LIGHT : SDR_TYPE_PATH_TRACING, 0,
		m_pipelineLayout.get());
	if (!m_pipeline) {
		return RasterLight::All;
	}
	if (hasBouncePass()) {
		m_lightBouncePipeline =
			getPipelineManager()->getComputePipeline(SDR_TYPE_LIGHT_BOUNCE, 0, m_pipelineLayout.get());
		if (!m_lightBouncePipeline) {
			return RasterLight::All;
		}
	}
	m_passSet = getDescriptorManager()->allocateFrameSet(m_setLayout.get());
	if (!direct || !m_passSet) {
		return RasterLight::All;
	}
	// Without the denoiser, the image has noise
	if (path_tracing_denoiser_active()) {
		m_lightChangePipeline =
			getPipelineManager()->getComputePipeline(SDR_TYPE_LIGHT_CHANGE, 0, m_pipelineLayout.get());
		m_denoise = m_lightChangePipeline && m_denoiser.prepare(cmd);
	}
	return Path_tracing_settings.mode == PathTracingMode::DirectLight ? RasterLight::Ambient : RasterLight::None;
}

void VulkanPathTracing::execute(vk::CommandBuffer cmd, const SCP_vector<RtLight>& lights)
{
	if (!m_passSet) {
		return;
	}

	const auto& settings = Path_tracing_settings;
	auto& view = m_views[getPathTracingView()];
	const auto* table = getBindlessTable();
	const auto* raytracing = getRaytracingManager();
	const vk::DescriptorBufferInfo records = raytracing->getHitRecords();
	const bool direct = settings.mode != PathTracingMode::Reference;
	const bool global = settings.mode == PathTracingMode::GlobalIllumination;
	const bool bounces = !direct || global;
	const bool accumulate = !direct || settings.test != PathTracingTest::None;

	GR_DEBUG_SCOPE("Path tracing");

	auto* texMgr = getTextureManager();
	vk::DescriptorImageInfo environmentInfo = getDescriptorManager()->getFallbacks().textureCube;
	bool environment = false;
	if (bounces && settings.environment && ENVMAP > 0 && texMgr->ensureCubemapUploaded(ENVMAP)) {
		const auto* slot = texMgr->getTextureSlot(ENVMAP);
		if (slot && slot->imageView && slot->isCubemap) {
			environmentInfo.imageView = slot->imageView;
			environment = true;
		}
	}

	// The G-buffer has the jitter of the upscaler. In the reference, the jitter would start a new image in each frame.
	const vk::Viewport viewport =
		direct ? getStateTracker()->getJitteredViewport() : getStateTracker()->getPixelViewport();
	const RtCamera camera = getRtCamera(viewport);
	vec3d ambient = vmd_zero_vector;
	if (bounces && settings.test != PathTracingTest::Furnace) {
		gr_get_ambient_light(&ambient);
		ambient *= settings.ambient;
	}
	if (accumulate) {
		updateKey(camera, lights, ambient, environment);
	}

	PathTracingData data = {};
	data.camera = camera;
	data.ambientLight = {{{ambient.xyz.x, ambient.xyz.y, ambient.xyz.z, 0.0f}}};
	const vec3d forward = getRtViewOrientation().vec.fvec;
	data.viewForward = {{{forward.xyz.x, forward.xyz.y, forward.xyz.z, 0.0f}}};
	data.width = m_output.width;
	data.height = m_output.height;
	data.pixelAngle = getRtPixelAngle(viewport);
	data.cullMask = getCameraRayCullMask();
	data.shadowCullMask = shadow_ray_params_deferred().cull_mask;
	data.lightCount = static_cast<uint32_t>(lights.size());
	data.directionalCount = countDirectionalLights(lights);
	data.sampleCount = static_cast<uint32_t>(direct ? std::clamp(settings.light_rays, 1, PATH_TRACING_MAX_LIGHT_RAYS)
													: std::clamp(settings.samples, 1, PATH_TRACING_MAX_SAMPLES));
	if (accumulate) {
		data.firstSample = view.samples;
		data.sampleCount = std::min(data.sampleCount, MAX_ACCUMULATED_SAMPLES - view.samples);
	} else {
		data.firstSample = m_randomIndex;
		m_randomIndex += data.sampleCount;
	}
	int maxBounces = 0;
	if (global) {
		maxBounces = std::clamp(settings.gi_bounces, 1, PATH_TRACING_MAX_GI_BOUNCES);
	} else if (!direct && settings.test != PathTracingTest::Direct) {
		maxBounces = std::clamp(settings.bounces, 0, PATH_TRACING_MAX_BOUNCES);
	}
	data.maxBounces = static_cast<uint32_t>(maxBounces);
	data.test = static_cast<uint32_t>(settings.test);
	data.useEnvironment = environment ? 1 : 0;
	data.useGlowMaps = settings.glow_maps ? 1 : 0;
	data.shadowBiasMin = Rt_shadow_bias_min;
	data.shadowBiasMax = Rt_shadow_bias_max;
	data.denoise = m_denoise ? 1 : 0;

	// The denoiser compares the lights of this frame and of the last frame
	SCP_vector<RtLight> allLights = lights;
	data.previousLightCount = 0;
	bool lightsChanged = false;
	if (m_denoise) {
		vec3d originChange;
		vm_vec_sub(&originChange, &view.previousOrigin, &Shadow_rt_tlas_origin);
		for (RtLight light : view.previousLights) {
			if (light.type != LT_DIRECTIONAL) {
				vm_vec_add2(&light.position, &originChange);
			}
			allLights.push_back(light);
		}
		data.previousLightCount = static_cast<uint32_t>(view.previousLights.size());
		data.previousDirectionalCount = countDirectionalLights(view.previousLights);
		lightsChanged = view.previousLights.size() != lights.size() ||
			(!lights.empty() &&
				memcmp(lights.data(), allLights.data() + lights.size(), lights.size() * sizeof(RtLight)) != 0);
		view.previousLights = lights;
		view.previousOrigin = Shadow_rt_tlas_origin;
	}

	// The reference reads all lights, so that it is also a check of the grid
	LightGrid grid;
	if (direct) {
		grid = buildLightGrid(allLights, lights.size());
	}
	data.gridLightsOutside = grid.lightsOutside ? 1 : 0;
	data.gridCellSize = grid.cellSize;
	data.gridOrigin = {{{grid.origin.xyz.x, grid.origin.xyz.y, grid.origin.xyz.z, 0.0f}}};
	std::copy(grid.size.begin(), grid.size.end(), data.gridSize.begin());

	auto* descriptorMgr = getDescriptorManager();
	const uint32_t frame = descriptorMgr->getCurrentFrame();
	const uint32_t counterRegion =
		(frame * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES)) + static_cast<uint32_t>(Lighting_mode);
	if (openxr_get_current_eye() == 0) { // Both eyes write the region before the GPU runs
		collectCounters(counterRegion);
	}
	if (accumulate) {
		view.samples += data.sampleCount;
		++view.frames;
		m_frameSamples[counterRegion] =
			data.sampleCount > 0 && view.frames >= MIN_LOGGED_FRAMES ? view.samples : 0;
	}
	if (Lighting_mode == lighting_mode::NORMAL) {
		Path_tracing_sample_count = static_cast<int>(view.samples);
	}

	// Without accumulation, the shader does not use the image, but the descriptor must be valid
	const vk::DescriptorImageInfo accumulationInfo(nullptr,
		accumulate ? view.accumulation.view : m_views[0].accumulation.view, vk::ImageLayout::eGeneral);
	const vk::DescriptorImageInfo outputInfo(nullptr, m_output.view, vk::ImageLayout::eGeneral);
	// Without the denoiser, the shader does not use these images, but the descriptors must be valid
	std::array<vk::DescriptorImageInfo, VulkanDenoiser::TRACE_IMAGE_COUNT> denoiserInfos;
	for (uint32_t i = 0; i < denoiserInfos.size(); ++i) {
		denoiserInfos[i] = vk::DescriptorImageInfo(nullptr, m_denoise ? m_denoiser.traceImage(i) : m_output.view,
			vk::ImageLayout::eGeneral);
	}
	const auto sampled = [this](vk::ImageView image) {
		return vk::DescriptorImageInfo(m_ctx->linearSampler, image, vk::ImageLayout::eShaderReadOnlyOptimal);
	};
	const std::array<vk::DescriptorImageInfo, GBUFFER_TEXTURES> gbufferInfos = {sampled(m_sceneColor->view),
		sampled(m_gbuffer->positionView()), sampled(m_gbuffer->normalView()), sampled(m_gbuffer->specularView())};
	const vk::DescriptorImageInfo emissiveInfo = sampled(m_gbuffer->emissiveView());
	const vk::DescriptorImageInfo compositeInfo = sampled(m_gbuffer->compositeView());
	const vk::DescriptorBufferInfo uniformInfo(m_ctx->scratchRing.buffer(),
		m_ctx->scratchRing.alloc(frame, &data, sizeof(data)), sizeof(data));
	const vk::DescriptorBufferInfo counterInfo(m_counterBuffer, counterRegion * COUNTER_REGION_SIZE, COUNTER_REGION_SIZE);
	const vk::DescriptorBufferInfo lightInfo = uploadRtLights(m_lightBuffer, allLights);
	const vk::DescriptorBufferInfo gridInfo =
		uploadStorageData(m_gridBuffer, grid.data.data(), grid.data.size() * sizeof(uint32_t));
	const vk::AccelerationStructureKHR tlas = raytracing->getTlasForShaderBinding();
	const vk::WriteDescriptorSetAccelerationStructureKHR tlasInfo(1, &tlas);

	const std::array<vk::WriteDescriptorSet, 16> writes = {{
		{m_passSet, 0, 0, 1, vk::DescriptorType::eStorageImage, &accumulationInfo},
		{m_passSet, 1, 0, 1, vk::DescriptorType::eUniformBuffer, nullptr, &uniformInfo},
		{m_passSet, 2, 0, 1, vk::DescriptorType::eAccelerationStructureKHR, nullptr, nullptr, nullptr, &tlasInfo},
		{m_passSet, 3, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &records},
		{m_passSet, 4, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &lightInfo},
		{m_passSet, 5, 0, 1, vk::DescriptorType::eCombinedImageSampler, &emissiveInfo},
		{m_passSet, 6, 0, 1, vk::DescriptorType::eCombinedImageSampler, &compositeInfo},
		{m_passSet, 7, 0, 1, vk::DescriptorType::eCombinedImageSampler, &environmentInfo},
		{m_passSet, 8, 0, 1, vk::DescriptorType::eStorageImage, &outputInfo},
		{m_passSet, 9, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &counterInfo},
		{m_passSet, 10, 0, GBUFFER_TEXTURES, vk::DescriptorType::eCombinedImageSampler, gbufferInfos.data()},
		{m_passSet, 11, 0, 1, vk::DescriptorType::eStorageImage, &denoiserInfos[0]},
		{m_passSet, 12, 0, 1, vk::DescriptorType::eStorageImage, &denoiserInfos[1]},
		{m_passSet, 13, 0, 1, vk::DescriptorType::eStorageImage, &denoiserInfos[2]},
		{m_passSet, 14, 0, 1, vk::DescriptorType::eStorageImage, &denoiserInfos[3]},
		{m_passSet, 15, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &gridInfo},
	}};
	m_ctx->device.updateDescriptorSets(writes, nullptr);

	// The G-buffer pass and the light pass ended before this function. The dependency of the light pass ends at the
	// fragment stage. The frame before this one wrote the accumulation image. The view before this one copied m_output.
	cmdMemoryBarrier(cmd,
		vk::PipelineStageFlagBits2::eColorAttachmentOutput | vk::PipelineStageFlagBits2::eFragmentShader |
			vk::PipelineStageFlagBits2::eComputeShader | vk::PipelineStageFlagBits2::eAllTransfer,
		vk::AccessFlagBits2::eColorAttachmentWrite | vk::AccessFlagBits2::eShaderStorageWrite,
		vk::PipelineStageFlagBits2::eComputeShader,
		vk::AccessFlagBits2::eShaderSampledRead | vk::AccessFlagBits2::eShaderStorageRead |
			vk::AccessFlagBits2::eShaderStorageWrite);

	const std::array<vk::DescriptorSet, 2> sets = {table->set(), m_passSet};
	cmd.bindPipeline(vk::PipelineBindPoint::eCompute, m_pipeline);
	cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute, m_pipelineLayout.get(), VulkanBindlessTable::SET_INDEX,
		sets, nullptr);
	{
		TRACE_SCOPE(tracing::PathTracing);
		cmd.dispatch((m_output.width + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE,
			(m_output.height + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE, 1);

		if (hasBouncePass()) {
			cmdMemoryBarrier(cmd,
				vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageWrite,
				vk::PipelineStageFlagBits2::eComputeShader,
				vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite);
			cmd.bindPipeline(vk::PipelineBindPoint::eCompute, m_lightBouncePipeline);
			cmd.dispatch((m_output.width + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE,
				(m_output.height + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE, 1);
		}

		// The trace writes 0 for the change, so this pass has no work if the lights are the same as in the last frame
		if (lightsChanged) {
			cmdMemoryBarrier(cmd,
				vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageWrite,
				vk::PipelineStageFlagBits2::eComputeShader,
				vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite);
			cmd.bindPipeline(vk::PipelineBindPoint::eCompute, m_lightChangePipeline);
			constexpr uint32_t BLOCK_SIZE = 2 * WORKGROUP_SIZE; // One pixel of each 2x2 block
			cmd.dispatch((m_output.width + BLOCK_SIZE - 1) / BLOCK_SIZE,
				(m_output.height + BLOCK_SIZE - 1) / BLOCK_SIZE, 1);
		}
	}

	if (m_denoise) {
		m_denoiser.execute(cmd, camera, data.pixelAngle, m_output.view);
	}

	// For the copy, for collectCounters(), and for the next passes that change the layout of the G-buffer images
	cmdMemoryBarrier(cmd,
		vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageWrite,
		vk::PipelineStageFlagBits2::eAllTransfer | vk::PipelineStageFlagBits2::eColorAttachmentOutput |
			vk::PipelineStageFlagBits2::eFragmentShader | vk::PipelineStageFlagBits2::eHost,
		vk::AccessFlagBits2::eTransferRead | vk::AccessFlagBits2::eHostRead);

	copyImageToImage(cmd,
		m_output.image, vk::ImageLayout::eGeneral, vk::ImageLayout::eGeneral,
		m_gbuffer->compositeImage(), vk::ImageLayout::eShaderReadOnlyOptimal, vk::ImageLayout::eShaderReadOnlyOptimal,
		m_ctx->sceneExtent);
}

} // namespace graphics::vulkan
