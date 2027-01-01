#include "VulkanPathTracingAccumulator.h"

#include "VulkanDescriptorManager.h"
#include "VulkanRaytracing.h"
#include "gr_vulkan.h"

#include "graphics/path_tracing.h"
#include "parse/encrypt.h"
#include "render/3d.h"
#include "starfield/starfield.h"

namespace graphics::vulkan {

namespace {

// These values must match path-tracing-pass.sdr
constexpr double LIGHT_FIXED_POINT = 1024.0;
constexpr double DIFFERENCE_FIXED_POINT = 1048576.0;

constexpr uint32_t MAX_ACCUMULATED_SAMPLES = 1 << 16; // The precision of the sum limits this
// Images with fewer frames are usual during a movement, so do not log them
constexpr uint32_t MIN_LOGGED_FRAMES = 8;
constexpr std::array<const char*, 7> KEY_NAMES = {"camera", "lights", "objects", "materials", "environment",
	"ambient light", "settings"};

template <typename T>
uint32_t hashValues(const SCP_vector<T>& values)
{
	return values.empty() ? 0 : hash_fnv1a(values.data(), values.size() * sizeof(T));
}

bool isPowerOfTwo(uint32_t value)
{
	return value != 0 && (value & (value - 1)) == 0;
}

} // namespace

void PathTracingAccumulator::destroy()
{
	for (auto& view : m_views) {
		m_ctx->destroyTarget(view.image);
	}
	m_counters.destroy(*m_ctx);
}

bool PathTracingAccumulator::prepare(vk::CommandBuffer cmd)
{
	auto& view = m_views[static_cast<size_t>(Lighting_mode)];
	const vk::Extent2D extent = m_ctx->sceneExtent;
	if (view.image.width != extent.width || view.image.height != extent.height) {
		view.samples = 0;
	}
	return m_ctx->resizeStorageTarget(cmd, view.image, extent, vk::Format::eR32G32B32A32Sfloat) &&
		m_counters.create(*m_ctx, COUNTER_COUNT, COUNTER_REGIONS);
}

PathTracingAccumulator::Samples PathTracingAccumulator::addSamples(const Scene& scene, uint32_t wanted)
{
	updateKey(scene);

	auto& view = m_views[static_cast<size_t>(Lighting_mode)];
	const Samples samples = {view.samples, std::min(wanted, MAX_ACCUMULATED_SAMPLES - view.samples)};

	const uint32_t region = counterRegion();
	collectCounters(region);
	view.samples += samples.count;
	++view.frames;
	m_frameSamples[region] = samples.count > 0 && view.frames >= MIN_LOGGED_FRAMES ? view.samples : 0;
	if (Lighting_mode == lighting_mode::NORMAL) {
		Path_tracing_sample_count = static_cast<int>(view.samples);
	}
	return samples;
}

uint32_t PathTracingAccumulator::counterRegion()
{
	return (getDescriptorManager()->getCurrentFrame() * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES)) +
		static_cast<uint32_t>(Lighting_mode);
}

// Logs the counters that this frame slot wrote before
void PathTracingAccumulator::collectCounters(uint32_t region)
{
	auto& view = m_views[static_cast<size_t>(Lighting_mode)];
	std::array<uint32_t, COUNTER_COUNT> values;
	m_counters.collect(*m_ctx, region, values.data());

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

	const auto& settings = Path_tracing_settings;
	if (settings.mode == PathTracingMode::Reference &&
			(settings.test == PathTracingTest::Furnace || settings.test == PathTracingTest::Direct)) {
		const double percent = 100.0 / std::max<double>(values[6], 1.0);
		mprintf(("Path tracing test: %u pixels with light. Error above 1%%: %.4f%%, 3%%: %.4f%%, 10%%: %.4f%%\n",
			values[6], values[7] * percent, values[8] * percent, values[9] * percent));
	}
}

// Starts a new image if a part of the scene is different from that of the last frame
void PathTracingAccumulator::updateKey(const Scene& scene)
{
	const auto* raytracing = getRaytracingManager();
	const auto& settings = Path_tracing_settings;
	auto& view = m_views[static_cast<size_t>(Lighting_mode)];

	// The scene data is relative to the camera, so also use the camera position in the world
	std::array<float, sizeof(RtCamera) / sizeof(float) + 3> cameraValues;
	memcpy(cameraValues.data(), &scene.camera, sizeof(RtCamera));
	memcpy(cameraValues.data() + sizeof(RtCamera) / sizeof(float), &Eye_position, sizeof(vec3d));

	const std::array<uint32_t, 3> environmentValues = {scene.environment ? 1u : 0u, static_cast<uint32_t>(ENVMAP),
		Environment_map_generation};
	const std::array<int, 7> settingValues = {static_cast<int>(settings.mode), settings.light_rays, settings.bounces,
		settings.gi_bounces,
		settings.environment ? 1 : 0, settings.glow_maps ? 1 : 0, static_cast<int>(settings.test)};

	const decltype(view.key) key = {hash_fnv1a(cameraValues.data(), sizeof(cameraValues)),
		hashValues(scene.lights),
		raytracing->getInstanceHash(),
		raytracing->getRecordHash(),
		hash_fnv1a(environmentValues.data(), sizeof(environmentValues)),
		hash_fnv1a(&scene.ambient, sizeof(vec3d)),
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

} // namespace graphics::vulkan
