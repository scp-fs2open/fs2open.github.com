#include "VulkanPostProcessingRtDebug.h"

#include "cmdline/cmdline.h"
#include "lighting/lighting.h"

namespace graphics::vulkan {

namespace {

// These values must match rt-debug-c.sdr
constexpr uint32_t CLASS_COUNT = 5;
constexpr uint32_t LIMIT_COUNT = 3;
constexpr std::array<const char*, 7> CHANNEL_NAMES = {
	"albedo", "normal", "specular", "emissive", "gloss", "ambient occlusion", "fresnel"};

} // namespace

void VulkanRtDebug::logCounters(const Totals& totals) const
{
	const auto logClasses = [&totals](const char* name, uint32_t first) {
		mprintf(("Ray tracing comparison, %s pixels for each frame: %.1f empty, %.1f raster only, %.1f traced only, "
				 "%.1f different depth, %.1f match\n",
			name,
			static_cast<double>(totals.counters[first]) / totals.frames,
			static_cast<double>(totals.counters[first + 1]) / totals.frames,
			static_cast<double>(totals.counters[first + 2]) / totals.frames,
			static_cast<double>(totals.counters[first + 3]) / totals.frames,
			static_cast<double>(totals.counters[first + 4]) / totals.frames));
	};
	logClasses("interior", 0);
	logClasses("edge", CLASS_COUNT);

	// The material counters include only the interior pixels with the same depth
	const double percent = 100.0 / static_cast<double>(std::max<uint64_t>(totals.counters[CLASS_COUNT - 1], 1));
	for (uint32_t i = 0; i < CHANNEL_NAMES.size(); ++i) {
		const uint64_t* counts = &totals.counters[CLASS_COUNT * 2 + i * LIMIT_COUNT];
		mprintf(("Ray tracing comparison, %s: %.3f%% above the low limit, %.3f%% medium, %.3f%% high\n",
			CHANNEL_NAMES[i],
			static_cast<double>(counts[0]) * percent,
			static_cast<double>(counts[1]) * percent,
			static_cast<double>(counts[2]) * percent));
	}
}

void VulkanRtDebug::execute(vk::CommandBuffer cmd)
{
	static_assert(COUNTER_COUNT >= CLASS_COUNT * 2 + CHANNEL_NAMES.size() * LIMIT_COUNT);

	if (Cmdline_gr_rt_debug > 0 && !isRtDebugModeValid() && !m_reportedMode) {
		mprintf(("Vulkan: %d is not a valid ray tracing debug mode\n", Cmdline_gr_rt_debug));
		m_reportedMode = true;
	}
	// The cockpit has its own camera, so trace only for the main scene
	if (!isRtDebugModeValid() || getRtDebugSource() > RtDebugSource::Difference ||
			Lighting_mode != lighting_mode::NORMAL) {
		return;
	}
	draw(cmd, SDR_TYPE_RT_DEBUG, nullptr);
}

} // namespace graphics::vulkan
