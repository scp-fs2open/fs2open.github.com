#include "VulkanPostProcessingPathTracing.h"

#include "VulkanBarrier.h"
#include "VulkanBindless.h"
#include "VulkanBuffer.h"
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
#include "graphics/shadows.h"
#include "lighting/lighting.h"
#include "render/3d.h"
#include "tracing/tracing.h"

namespace graphics::vulkan {

namespace {

// These values must match path-tracing-pass.sdr
constexpr uint32_t WORKGROUP_SIZE = 8; // width and height
constexpr uint32_t GBUFFER_TEXTURES = 4;

// Must match PathTracingData in path-tracing-pass.sdr
struct alignas(16) PathTracingData {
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
	uint32_t bouncePass;
	uint32_t pad[3]; // The structure size must be a multiple of 16 bytes
};
static_assert(sizeof(PathTracingData) <= PostProcessContext::SCRATCH_UBO_SLOT_SIZE);

uint32_t countDirectionalLights(const SCP_vector<RtLight>& lights)
{
	return static_cast<uint32_t>(std::count_if(lights.begin(), lights.end(),
		[](const RtLight& light) { return light.type == LT_DIRECTIONAL; }));
}

} // namespace

void VulkanPathTracing::shutdown()
{
	if (!m_ctx) {
		return;
	}

	m_denoiser.shutdown();
	if (m_accumulator) {
		m_accumulator->destroy();
		m_accumulator.reset();
	}
	m_views = {};
	m_ctx->destroyTarget(m_output);
	m_ctx->destroyTarget(m_placeholderImage);
	m_placeholderCounters.destroy(*m_ctx);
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

// Without accumulation, the shaders do not use the image and nothing reads the counters. But the descriptors must be valid.
bool VulkanPathTracing::createPlaceholders(vk::CommandBuffer cmd)
{
	return m_ctx->resizeStorageTarget(cmd, m_placeholderImage, vk::Extent2D(1, 1), vk::Format::eR32G32B32A32Sfloat) &&
		m_placeholderCounters.create(*m_ctx, PathTracingAccumulator::COUNTER_COUNT, 1);
}

// Selects the passes and the raster light for the settings. Returns no plan if the raster path must draw all lights.
std::optional<VulkanPathTracing::Plan> VulkanPathTracing::makePlan(const LightTest& lightTest)
{
	const auto& settings = Path_tracing_settings;
	if (!path_tracing_active() || m_failed || !getRaytracingManager()->getHitRecords().buffer) {
		return std::nullopt;
	}
	// The camera rays start at one point, which is wrong for the orthographic view of the lab (a1d[15] == 1)
	if (gr_projection_matrix.a1d[15] != 0.0f) {
		return std::nullopt;
	}

	Plan plan;
	plan.reference = settings.mode == PathTracingMode::Reference;
	plan.accumulate = plan.reference || settings.test != PathTracingTest::None;
	// The rays of the reference start at the camera, so in the cockpit pass they would trace the main scene again. A mod can
	// stop the shadows of the cockpit, and rays then cannot hit the cockpit.
	if (Lighting_mode == lighting_mode::COCKPIT && (plan.reference || Shadow_disable_overrides.disable_cockpit)) {
		return std::nullopt;
	}
	// The light test needs the raster lights
	if (!plan.reference && lightTest.active) {
		return std::nullopt;
	}

	const bool global = settings.mode == PathTracingMode::GlobalIllumination;
	if (plan.reference) {
		plan.rasterLight = RasterLight::All;
		plan.samples = std::clamp(settings.samples, 1, PATH_TRACING_MAX_SAMPLES);
		plan.maxBounces =
			settings.test == PathTracingTest::Direct ? 0 : std::clamp(settings.bounces, 0, PATH_TRACING_MAX_BOUNCES);
	} else {
		plan.rasterLight = global ? RasterLight::None : RasterLight::Ambient;
		plan.samples = std::clamp(settings.light_rays, 1, PATH_TRACING_MAX_LIGHT_RAYS);
		plan.maxBounces = global ? std::clamp(settings.gi_bounces, 1, PATH_TRACING_MAX_GI_BOUNCES) : 0;
	}
	plan.ambient = plan.reference || global;

	const auto getPipeline = [this](shader_type type) {
		return getPipelineManager()->getComputePipeline(type, 0, m_pipelineLayout.get());
	};
	if (!createLayouts()) {
		m_failed = true;
		return std::nullopt;
	}
	plan.trace = getPipeline(plan.reference ? SDR_TYPE_PATH_TRACING : SDR_TYPE_DIRECT_LIGHT);
	if (!plan.trace) {
		return std::nullopt;
	}
	if (global || (!plan.reference && settings.test == PathTracingTest::AllLights)) {
		plan.bounce = getPipeline(SDR_TYPE_LIGHT_BOUNCE);
		if (!plan.bounce) {
			return std::nullopt;
		}
	}
	if (path_tracing_denoiser_active()) {
		plan.lightChange = getPipeline(SDR_TYPE_LIGHT_CHANGE);
		plan.denoise = static_cast<bool>(plan.lightChange);
	}
	return plan;
}

RasterLight VulkanPathTracing::prepare(vk::CommandBuffer cmd, const LightTest& lightTest)
{
	m_plan = makePlan(lightTest);
	if (!m_plan) {
		return RasterLight::All;
	}

	if (m_plan->accumulate && !m_accumulator) {
		m_accumulator = std::make_unique<PathTracingAccumulator>(*m_ctx);
	}
	if (!(m_plan->accumulate ? m_accumulator->prepare(cmd) : createPlaceholders(cmd)) ||
			!m_ctx->resizeStorageTarget(cmd, m_output, m_ctx->sceneExtent, vk::Format::eR16G16B16A16Sfloat)) {
		m_failed = true;
		m_plan.reset();
		return RasterLight::All;
	}
	m_plan->passSet = getDescriptorManager()->allocateFrameSet(m_setLayout.get());
	if (!m_plan->passSet) {
		m_plan.reset();
		return RasterLight::All;
	}
	// Without the denoiser, the image has noise
	m_plan->denoise = m_plan->denoise && m_denoiser.prepare(cmd);
	return m_plan->rasterLight;
}

// Adds the lights of the last frame, because the denoiser compares them with the lights of this frame
VulkanPathTracing::TraceLights VulkanPathTracing::addPreviousLights(const SCP_vector<RtLight>& lights)
{
	auto& view = m_views[getPathTracingView()];
	TraceLights result;
	result.all = lights;

	vec3d originChange;
	vm_vec_sub(&originChange, &view.previousOrigin, &Shadow_rt_tlas_origin);
	for (RtLight light : view.previousLights) {
		if (light.type != LT_DIRECTIONAL) {
			vm_vec_add2(&light.position, &originChange);
		}
		result.all.push_back(light);
	}
	result.previousCount = static_cast<uint32_t>(view.previousLights.size());
	result.previousDirectionalCount = countDirectionalLights(view.previousLights);
	result.changed = view.previousLights.size() != lights.size() ||
		(!lights.empty() &&
			memcmp(lights.data(), result.all.data() + lights.size(), lights.size() * sizeof(RtLight)) != 0);
	view.previousLights = lights;
	view.previousOrigin = Shadow_rt_tlas_origin;
	return result;
}

void VulkanPathTracing::execute(vk::CommandBuffer cmd, const SCP_vector<RtLight>& lights)
{
	if (!m_plan) {
		return;
	}

	const Plan& plan = *m_plan;
	const auto& settings = Path_tracing_settings;
	const auto* table = getBindlessTable();
	const auto* raytracing = getRaytracingManager();
	const vk::DescriptorBufferInfo records = raytracing->getHitRecords();

	GR_DEBUG_SCOPE("Path tracing");

	auto* texMgr = getTextureManager();
	vk::DescriptorImageInfo environmentInfo = getDescriptorManager()->getFallbacks().textureCube;
	bool environment = false;
	if (plan.ambient && settings.environment && ENVMAP > 0 && texMgr->ensureCubemapUploaded(ENVMAP)) {
		const auto* slot = texMgr->getTextureSlot(ENVMAP);
		if (slot && slot->imageView && slot->isCubemap) {
			environmentInfo.imageView = slot->imageView;
			environment = true;
		}
	}

	// The G-buffer has the jitter of the upscaler. In the reference, the jitter would start a new image in each frame.
	const vk::Viewport viewport =
		plan.reference ? getStateTracker()->getPixelViewport() : getStateTracker()->getJitteredViewport();
	const RtCamera camera = getRtCamera(viewport);
	vec3d ambient = vmd_zero_vector;
	if (plan.ambient && settings.test != PathTracingTest::Furnace) {
		ambient = getDeferredAmbientLight();
		ambient *= settings.ambient;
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
	data.sampleCount = static_cast<uint32_t>(plan.samples);
	if (plan.accumulate) {
		const auto samples = m_accumulator->addSamples({camera, lights, ambient, environment}, data.sampleCount);
		data.firstSample = samples.first;
		data.sampleCount = samples.count;
	} else {
		data.firstSample = m_randomIndex;
		m_randomIndex += data.sampleCount;
	}
	data.maxBounces = static_cast<uint32_t>(plan.maxBounces);
	data.bouncePass = plan.bounce ? 1 : 0;
	data.test = static_cast<uint32_t>(settings.test);
	data.useEnvironment = environment ? 1 : 0;
	data.useGlowMaps = settings.glow_maps ? 1 : 0;
	data.shadowBiasMin = Rt_shadow_bias_min;
	data.shadowBiasMax = Rt_shadow_bias_max;
	data.denoise = plan.denoise ? 1 : 0;

	const TraceLights traceLights = plan.denoise ? addPreviousLights(lights) : TraceLights{lights};
	data.previousLightCount = traceLights.previousCount;
	data.previousDirectionalCount = traceLights.previousDirectionalCount;

	// The reference reads all lights, so that it is also a check of the grid
	LightGrid grid;
	if (!plan.reference) {
		grid = buildLightGrid(traceLights.all, lights.size());
	}
	data.gridLightsOutside = grid.lightsOutside ? 1 : 0;
	data.gridCellSize = grid.cellSize;
	data.gridOrigin = {{{grid.origin.xyz.x, grid.origin.xyz.y, grid.origin.xyz.z, 0.0f}}};
	std::copy(grid.size.begin(), grid.size.end(), data.gridSize.begin());

	const vk::DescriptorImageInfo accumulationInfo(nullptr,
		plan.accumulate ? m_accumulator->image() : m_placeholderImage.view, vk::ImageLayout::eGeneral);
	const vk::DescriptorBufferInfo counterInfo =
		plan.accumulate ? m_accumulator->counters() : m_placeholderCounters.getRegion(0);
	const vk::DescriptorImageInfo outputInfo(nullptr, m_output.view, vk::ImageLayout::eGeneral);
	// Without the denoiser, the shader does not use these images, but the descriptors must be valid
	std::array<vk::DescriptorImageInfo, VulkanDenoiser::TRACE_IMAGE_COUNT> denoiserInfos;
	for (uint32_t i = 0; i < denoiserInfos.size(); ++i) {
		denoiserInfos[i] = vk::DescriptorImageInfo(nullptr, plan.denoise ? m_denoiser.traceImage(i) : m_output.view,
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
		m_ctx->scratchRing.alloc(getDescriptorManager()->getCurrentFrame(), &data, sizeof(data)), sizeof(data));
	const vk::DescriptorBufferInfo lightInfo = uploadRtLights(m_lightBuffer, traceLights.all);
	const vk::DescriptorBufferInfo gridInfo =
		uploadStorageData(m_gridBuffer, grid.data.data(), grid.data.size() * sizeof(uint32_t));
	const vk::AccelerationStructureKHR tlas = raytracing->getTlasForShaderBinding();
	const vk::WriteDescriptorSetAccelerationStructureKHR tlasInfo(1, &tlas);

	const std::array<vk::WriteDescriptorSet, 16> writes = {{
		{plan.passSet, 0, 0, 1, vk::DescriptorType::eStorageImage, &accumulationInfo},
		{plan.passSet, 1, 0, 1, vk::DescriptorType::eUniformBuffer, nullptr, &uniformInfo},
		{plan.passSet, 2, 0, 1, vk::DescriptorType::eAccelerationStructureKHR, nullptr, nullptr, nullptr, &tlasInfo},
		{plan.passSet, 3, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &records},
		{plan.passSet, 4, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &lightInfo},
		{plan.passSet, 5, 0, 1, vk::DescriptorType::eCombinedImageSampler, &emissiveInfo},
		{plan.passSet, 6, 0, 1, vk::DescriptorType::eCombinedImageSampler, &compositeInfo},
		{plan.passSet, 7, 0, 1, vk::DescriptorType::eCombinedImageSampler, &environmentInfo},
		{plan.passSet, 8, 0, 1, vk::DescriptorType::eStorageImage, &outputInfo},
		{plan.passSet, 9, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &counterInfo},
		{plan.passSet, 10, 0, GBUFFER_TEXTURES, vk::DescriptorType::eCombinedImageSampler, gbufferInfos.data()},
		{plan.passSet, 11, 0, 1, vk::DescriptorType::eStorageImage, denoiserInfos.data()},
		{plan.passSet, 12, 0, 1, vk::DescriptorType::eStorageImage, &denoiserInfos[1]},
		{plan.passSet, 13, 0, 1, vk::DescriptorType::eStorageImage, &denoiserInfos[2]},
		{plan.passSet, 14, 0, 1, vk::DescriptorType::eStorageImage, &denoiserInfos[3]},
		{plan.passSet, 15, 0, 1, vk::DescriptorType::eStorageBuffer, nullptr, &gridInfo},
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

	const std::array<vk::DescriptorSet, 2> sets = {table->set(), plan.passSet};
	cmd.bindPipeline(vk::PipelineBindPoint::eCompute, plan.trace);
	cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute, m_pipelineLayout.get(), VulkanBindlessTable::SET_INDEX,
		sets, nullptr);
	{
		TRACE_SCOPE(tracing::PathTracing);
		cmd.dispatch((m_output.width + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE,
			(m_output.height + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE, 1);

		if (plan.bounce) {
			cmdMemoryBarrier(cmd,
				vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageWrite,
				vk::PipelineStageFlagBits2::eComputeShader,
				vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite);
			cmd.bindPipeline(vk::PipelineBindPoint::eCompute, plan.bounce);
			cmd.dispatch((m_output.width + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE,
				(m_output.height + WORKGROUP_SIZE - 1) / WORKGROUP_SIZE, 1);
		}

		// The trace writes 0 for the change, so this pass has no work if the lights are the same as in the last frame
		if (traceLights.changed) {
			cmdMemoryBarrier(cmd,
				vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageWrite,
				vk::PipelineStageFlagBits2::eComputeShader,
				vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite);
			cmd.bindPipeline(vk::PipelineBindPoint::eCompute, plan.lightChange);
			constexpr uint32_t BLOCK_SIZE = 2 * WORKGROUP_SIZE; // One pixel of each 2x2 block
			cmd.dispatch((m_output.width + BLOCK_SIZE - 1) / BLOCK_SIZE,
				(m_output.height + BLOCK_SIZE - 1) / BLOCK_SIZE, 1);
		}
	}

	if (plan.denoise) {
		m_denoiser.execute(cmd, camera, data.pixelAngle, m_output.view);
	}

	// For the copy, for the counters, and for the next passes that change the layout of the G-buffer images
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
