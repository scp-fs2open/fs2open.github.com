#include "VulkanLightGrid.h"

#include "lighting/lighting.h"
#include "math/vecmat.h"

namespace graphics::vulkan {

namespace {

constexpr uint32_t MAX_CELLS = 24; // for each axis
constexpr float MAX_DISTANCE = 2000.0f; // from the camera to the sides of the grid
constexpr size_t MIN_LIGHTS = 8; // With fewer lights, the lists do not save time
constexpr size_t MAX_LIGHTS = 65535; // The light count of a cell has 16 bits

struct Box {
	vec3d min;
	vec3d max;
};

Box getLightBox(const RtLight& light)
{
	Box box = {light.position, light.position};
	for (int axis = 0; axis < 3; ++axis) {
		if (light.type == LT_TUBE) {
			const float end = light.position.a1d[axis] + light.axis.a1d[axis];
			box.min.a1d[axis] = std::min(box.min.a1d[axis], end);
			box.max.a1d[axis] = std::max(box.max.a1d[axis], end);
		}
		box.min.a1d[axis] -= light.radius;
		box.max.a1d[axis] += light.radius;
	}
	return box;
}

// Calls a function with the index of each cell that a light can reach
template <typename Function>
void forEachCell(const LightGrid& grid, const RtLight& light, Function function)
{
	// The shader finds the cell of a surface with rounding errors
	const float margin = grid.cellSize * 0.001f;
	const Box box = getLightBox(light);
	std::array<int, 3> first;
	std::array<int, 3> last;
	for (int axis = 0; axis < 3; ++axis) {
		const auto size = static_cast<float>(grid.size[axis]);
		const float start = (box.min.a1d[axis] - margin - grid.origin.a1d[axis]) / grid.cellSize;
		const float end = (box.max.a1d[axis] + margin - grid.origin.a1d[axis]) / grid.cellSize;
		if (end < 0.0f || start >= size) {
			return;
		}
		first[axis] = static_cast<int>(std::max(start, 0.0f));
		last[axis] = static_cast<int>(std::min(end, size - 1.0f));
	}

	const float reach = light.radius + margin;
	for (int z = first[2]; z <= last[2]; ++z) {
		for (int y = first[1]; y <= last[1]; ++y) {
			for (int x = first[0]; x <= last[0]; ++x) {
				if (light.type != LT_TUBE) {
					const std::array<int, 3> cell = {x, y, z};
					float distanceSquared = 0.0f;
					for (int axis = 0; axis < 3; ++axis) {
						const float cellMin = grid.origin.a1d[axis] + (static_cast<float>(cell[axis]) * grid.cellSize);
						const float nearest =
							std::clamp(light.position.a1d[axis], cellMin, cellMin + grid.cellSize);
						const float offset = light.position.a1d[axis] - nearest;
						distanceSquared += offset * offset;
					}
					if (distanceSquared > reach * reach) {
						continue;
					}
				}
				function(static_cast<size_t>(x) +
					(grid.size[0] * (static_cast<size_t>(y) + (grid.size[1] * static_cast<size_t>(z)))));
			}
		}
	}
}

} // namespace

LightGrid buildLightGrid(const SCP_vector<RtLight>& lights, size_t currentCount)
{
	LightGrid grid;
	grid.lightsOutside = true;

	Box bounds = {{{{MAX_DISTANCE, MAX_DISTANCE, MAX_DISTANCE}}}, {{{-MAX_DISTANCE, -MAX_DISTANCE, -MAX_DISTANCE}}}};
	size_t count = 0;
	float radiusSum = 0.0f;
	bool outside = false;
	for (const auto& light : lights) {
		if (light.type == LT_DIRECTIONAL) {
			continue;
		}
		++count;
		radiusSum += std::min(light.radius, MAX_DISTANCE);
		const Box box = getLightBox(light);
		for (int axis = 0; axis < 3; ++axis) {
			bounds.min.a1d[axis] = std::min(bounds.min.a1d[axis], box.min.a1d[axis]);
			bounds.max.a1d[axis] = std::max(bounds.max.a1d[axis], box.max.a1d[axis]);
		}
	}
	if (count < MIN_LIGHTS || lights.size() > MAX_LIGHTS) {
		return grid;
	}

	float longest = 0.0f;
	for (int axis = 0; axis < 3; ++axis) {
		float& start = bounds.min.a1d[axis];
		float& end = bounds.max.a1d[axis];
		outside = outside || start < -MAX_DISTANCE || end > MAX_DISTANCE;
		start = std::max(start, -MAX_DISTANCE);
		end = std::min(end, MAX_DISTANCE);
		if (!(end > start)) {
			return grid;
		}
		longest = std::max(longest, end - start);
	}
	grid.lightsOutside = outside;
	grid.origin = bounds.min;
	// Much smaller cells than the lights only make the lists longer
	grid.cellSize = std::max({longest / static_cast<float>(MAX_CELLS), 0.5f * radiusSum / static_cast<float>(count), 1.0f});
	size_t cells = 1;
	for (int axis = 0; axis < 3; ++axis) {
		const float extent = bounds.max.a1d[axis] - bounds.min.a1d[axis];
		grid.size[axis] = std::clamp(static_cast<uint32_t>(std::ceil(extent / grid.cellSize)), 1u, MAX_CELLS + 1);
		cells *= grid.size[axis];
	}

	// Count the lights of each cell first, so that all lists fit in one array
	grid.data.assign(cells * 2, 0);
	for (size_t i = 0; i < lights.size(); ++i) {
		if (lights[i].type != LT_DIRECTIONAL) {
			const uint32_t increment = i < currentCount ? 1 : 1 << 16;
			forEachCell(grid, lights[i], [&](size_t cell) { grid.data[(cell * 2) + 1] += increment; });
		}
	}
	SCP_vector<uint32_t> next(cells);
	auto end = static_cast<uint32_t>(cells * 2);
	for (size_t cell = 0; cell < cells; ++cell) {
		const uint32_t counts = grid.data[(cell * 2) + 1];
		grid.data[cell * 2] = end;
		next[cell] = end;
		end += (counts & 0xffff) + (counts >> 16);
	}
	// The current lights are first in the light list, so they are also first in each cell
	grid.data.resize(end);
	for (size_t i = 0; i < lights.size(); ++i) {
		if (lights[i].type != LT_DIRECTIONAL) {
			forEachCell(grid, lights[i], [&](size_t cell) { grid.data[next[cell]++] = static_cast<uint32_t>(i); });
		}
	}
	return grid;
}

} // namespace graphics::vulkan
