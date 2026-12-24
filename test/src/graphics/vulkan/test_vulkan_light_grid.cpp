#include <gtest/gtest.h>
#include <graphics/vulkan/VulkanLightGrid.h>
#include <lighting/lighting.h>
#include <math/vecmat.h>

#include <random>

using graphics::vulkan::buildLightGrid;
using graphics::vulkan::LightGrid;
using graphics::vulkan::RtLight;

namespace {

float distanceToLight(const RtLight& light, const vec3d& point)
{
	if (light.type != LT_TUBE) {
		return vm_vec_dist(&light.position, &point);
	}
	vec3d toPoint;
	vm_vec_sub(&toPoint, &point, &light.position);
	const float t = std::clamp(vm_vec_dot(&toPoint, &light.axis) / vm_vec_mag_squared(&light.axis), 0.0f, 1.0f);
	vec3d nearest;
	vm_vec_scale_add(&nearest, &light.position, &light.axis, t);
	return vm_vec_dist(&nearest, &point);
}

// The same steps as findLights() in direct-light-c.sdr. Returns false if the point must use all lights.
bool findLights(const LightGrid& grid, const vec3d& point, SCP_vector<uint32_t>& current, SCP_vector<uint32_t>& previous)
{
	size_t cell = 0;
	size_t stride = 1;
	for (int axis = 0; axis < 3; ++axis) {
		const float coordinate = std::floor((point.a1d[axis] - grid.origin.a1d[axis]) / grid.cellSize);
		if (coordinate < 0.0f || coordinate >= static_cast<float>(grid.size[axis])) {
			return !grid.lightsOutside;
		}
		cell += stride * static_cast<size_t>(coordinate);
		stride *= grid.size[axis];
	}
	const auto first = grid.data.begin() + grid.data[cell * 2];
	const uint32_t counts = grid.data[(cell * 2) + 1];
	const auto middle = first + (counts & 0xffff);
	current.assign(first, middle);
	previous.assign(middle, middle + (counts >> 16));
	return true;
}

SCP_vector<RtLight> makeLights(size_t count, float extent, float maxRadius, uint32_t seed)
{
	std::mt19937 random(seed);
	std::uniform_real_distribution<float> position(-extent, extent);
	std::uniform_real_distribution<float> axis(-100.0f, 100.0f);
	std::uniform_real_distribution<float> radius(1.0f, maxRadius);
	const std::array<int, 3> types = {LT_TUBE, LT_POINT, LT_CONE};
	SCP_vector<RtLight> lights(count);
	for (size_t i = 0; i < count; ++i) {
		lights[i].type = types[i % types.size()];
		lights[i].position = {{{position(random), position(random), position(random)}}};
		lights[i].axis = {{{axis(random), axis(random), axis(random)}}};
		lights[i].radius = radius(random);
	}
	return lights;
}

void checkLists(const SCP_vector<RtLight>& lights, size_t currentCount, float extent)
{
	const LightGrid grid = buildLightGrid(lights, currentCount);
	std::mt19937 random(1);
	std::uniform_real_distribution<float> position(-extent, extent);
	for (int i = 0; i < 2000; ++i) {
		const vec3d point = {{{position(random), position(random), position(random)}}};
		SCP_vector<uint32_t> current;
		SCP_vector<uint32_t> previous;
		if (!findLights(grid, point, current, previous)) {
			continue;
		}
		for (uint32_t light = 0; light < lights.size(); ++light) {
			if (lights[light].type == LT_DIRECTIONAL) {
				continue;
			}
			const auto& list = light < currentCount ? current : previous;
			const auto uses = std::count(list.begin(), list.end(), light);
			EXPECT_LE(uses, 1);
			if (distanceToLight(lights[light], point) < lights[light].radius) {
				EXPECT_EQ(uses, 1) << "light " << light;
			}
		}
	}
}

} // namespace

TEST(VulkanLightGrid, CellsHaveAllLightsThatReachThem)
{
	checkLists(makeLights(200, 300.0f, 150.0f, 1), 120, 500.0f);
	checkLists(makeLights(200, 1500.0f, 80.0f, 2), 100, 1700.0f);
}

TEST(VulkanLightGrid, SurfacesFarAwayUseAllLights)
{
	auto lights = makeLights(50, 100.0f, 50.0f, 3);
	EXPECT_FALSE(buildLightGrid(lights, lights.size()).lightsOutside);

	// One large light and one light far away
	lights[1].radius = 50000.0f;
	lights[4].position = {{{30000.0f, 0.0f, 0.0f}}};
	EXPECT_TRUE(buildLightGrid(lights, lights.size()).lightsOutside);
	checkLists(lights, lights.size(), 2500.0f);
}

TEST(VulkanLightGrid, FewLightsNeedNoGrid)
{
	const auto lights = makeLights(3, 100.0f, 50.0f, 4);
	const LightGrid grid = buildLightGrid(lights, 3);
	EXPECT_EQ(grid.size[0], 0u);
	EXPECT_TRUE(grid.lightsOutside);
	EXPECT_TRUE(grid.data.empty());
}

TEST(VulkanLightGrid, DirectionalLightsAreNotInTheLists)
{
	auto lights = makeLights(20, 100.0f, 50.0f, 5);
	lights[0].type = LT_DIRECTIONAL;
	lights[10].type = LT_DIRECTIONAL;
	const LightGrid grid = buildLightGrid(lights, 10);
	const size_t cells = static_cast<size_t>(grid.size[0]) * grid.size[1] * grid.size[2];
	for (size_t i = cells * 2; i < grid.data.size(); ++i) {
		EXPECT_NE(grid.data[i], 0u);
		EXPECT_NE(grid.data[i], 10u);
	}
	checkLists(lights, 10, 200.0f);
}
