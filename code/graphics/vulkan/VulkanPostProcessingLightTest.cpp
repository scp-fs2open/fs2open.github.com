#include "VulkanPostProcessingLightTest.h"

#include "VulkanBuffer.h"
#include "VulkanRaytracing.h"
#include "VulkanRtView.h"

#include "graphics/path_tracing.h"
#include "lighting/lighting.h"

namespace graphics::vulkan {

namespace {

constexpr int FIRST_LIGHT_TYPE_CHANNEL = 3;

// These values must match light-test-c.sdr
constexpr std::array<const char*, 3> BRDF_MATERIAL_NAMES = {"plastic", "metal", "no Fresnel"};
constexpr uint32_t BRDF_BANDS = 16;
constexpr uint32_t FIRST_BRDF_COUNTER = 16;
constexpr double BRDF_FIXED_POINT = 4096.0;

bool isLightSource(RtDebugSource source)
{
	return source == RtDebugSource::Light || source == RtDebugSource::LightShadowed;
}

} // namespace

LightTest getLightTest()
{
	LightTest test;
	// The cockpit has its own light pass, which the test does not see
	if (!VulkanRaytracingManager::isHitDataWanted() || Lighting_mode != lighting_mode::NORMAL) {
		return test;
	}
	if (isRtDebugModeValid() && isLightSource(getRtDebugSource())) {
		test.active = true;
		test.shadows = getRtDebugSource() == RtDebugSource::LightShadowed;
		test.onlyType = std::max(getRtDebugChannel() - FIRST_LIGHT_TYPE_CHANNEL, -1);
	} else if (path_tracing_active() && Path_tracing_settings.mode == PathTracingMode::Reference &&
			Path_tracing_settings.test == PathTracingTest::Direct) {
		test.active = true;
		test.shadows = true;
	}
	return test;
}

void VulkanLightTest::shutdown()
{
	VulkanRtDebugPass::shutdown();
	if (m_lightBuffer.isValid()) {
		getBufferManager()->deleteBuffer(m_lightBuffer);
		m_lightBuffer = gr_buffer_handle::invalid();
	}
}

bool VulkanLightTest::isMaximum(uint32_t counter) const
{
	return getRtDebugSource() == RtDebugSource::Brdf && counter >= FIRST_BRDF_COUNTER &&
		(counter - FIRST_BRDF_COUNTER) % 3 == 2;
}

void VulkanLightTest::logCounters(const Totals& totals) const
{
	if (getRtDebugSource() == RtDebugSource::Brdf) {
		logBrdfCounters(totals);
	} else {
		logLightCounters(totals);
	}
}

void VulkanLightTest::logLightCounters(const Totals& totals) const
{
	const double percent = 100.0 / static_cast<double>(std::max<uint64_t>(totals.counters[1], 1));
	mprintf(("Light test, last frame: %d directional, %d point, %d tube, %d cone lights\n",
		m_lightCounts[0], m_lightCounts[1], m_lightCounts[2], m_lightCounts[3]));
	mprintf(("Light test: %.1f pixels for each frame, %.1f with light. Error above 1%%: %.4f%%, 3%%: %.4f%%, 10%%: %.4f%%\n",
		static_cast<double>(totals.counters[0]) / totals.frames,
		static_cast<double>(totals.counters[1]) / totals.frames,
		static_cast<double>(totals.counters[2]) * percent,
		static_cast<double>(totals.counters[3]) * percent,
		static_cast<double>(totals.counters[4]) * percent));
}

void VulkanLightTest::logBrdfCounters(const Totals& totals)
{
	const auto tiles = static_cast<double>(totals.counters[0]) / static_cast<double>(BRDF_MATERIAL_NAMES.size() * BRDF_BANDS);
	for (uint32_t material = 0; material < BRDF_MATERIAL_NAMES.size(); ++material) {
		for (uint32_t band = 0; band < BRDF_BANDS; ++band) {
			const uint64_t* counters = &totals.counters[FIRST_BRDF_COUNTER + (material * BRDF_BANDS + band) * 3];
			mprintf(("BRDF test, %s, roughness %.3f: BRDF sampling %.4f, uniform sampling %.4f, largest tile %.4f\n",
				BRDF_MATERIAL_NAMES[material], (band + 0.5f) / BRDF_BANDS,
				static_cast<double>(counters[0]) / tiles / BRDF_FIXED_POINT,
				static_cast<double>(counters[1]) / tiles / BRDF_FIXED_POINT,
				static_cast<double>(counters[2]) / BRDF_FIXED_POINT));
		}
	}
}

void VulkanLightTest::execute(vk::CommandBuffer cmd, const SCP_vector<RtLight>& lights)
{
	static_assert(COUNTER_COUNT >= FIRST_BRDF_COUNTER + BRDF_MATERIAL_NAMES.size() * BRDF_BANDS * 3);

	// The cockpit has its own light pass, which the test does not see
	if (!isRtDebugModeValid() || getRtDebugSource() < RtDebugSource::Light || Lighting_mode != lighting_mode::NORMAL) {
		return;
	}
	m_lightCounts = {};
	for (const auto& light : lights) {
		++m_lightCounts[light.type];
	}
	const Lights input = {uploadRtLights(m_lightBuffer, lights), static_cast<uint32_t>(lights.size())};
	draw(cmd, SDR_TYPE_LIGHT_TEST, &input);
}

} // namespace graphics::vulkan
