#include "nebula/poof_overdraw.h"

#include <array>
#include <cmath>

namespace {

// A quad gets at most one more corner from each of the five planes.
constexpr size_t MAX_CORNERS = 4 + 5;

struct clip_polygon {
	std::array<vec4, MAX_CORNERS> corners;
	size_t count = 0;
};

// Keeps the part of the polygon where distance() is not negative (Sutherland-Hodgman)
template <typename DistanceFunc>
clip_polygon clip_to_plane(const clip_polygon& in, DistanceFunc distance)
{
	clip_polygon out;
	auto add = [&out](const vec4& corner) {
		if (out.count < out.corners.size()) {
			out.corners[out.count++] = corner;
		}
	};

	for (size_t i = 0; i < in.count; ++i) {
		const vec4& current = in.corners[i];
		const vec4& next = in.corners[(i + 1) % in.count];
		const float current_dist = distance(current);
		const float next_dist = distance(next);

		if (current_dist >= 0.0f) {
			add(current);
		}
		if ((current_dist >= 0.0f) != (next_dist >= 0.0f)) {
			const float t = current_dist / (current_dist - next_dist);
			vec4 cut;
			for (size_t axis = 0; axis < 4; ++axis) {
				cut.a1d[axis] = current.a1d[axis] + (next.a1d[axis] - current.a1d[axis]) * t;
			}
			add(cut);
		}
	}

	return out;
}

} // namespace

float quad_screen_coverage(const vec4 (&corners)[4], float near_w)
{
	clip_polygon polygon;
	for (const auto& corner : corners) {
		polygon.corners[polygon.count++] = corner;
	}

	// The near plane must be first. It makes w positive for the divide below.
	polygon = clip_to_plane(polygon, [near_w](const vec4& v) { return v.xyzw.w - near_w; });
	polygon = clip_to_plane(polygon, [](const vec4& v) { return v.xyzw.w + v.xyzw.x; });
	polygon = clip_to_plane(polygon, [](const vec4& v) { return v.xyzw.w - v.xyzw.x; });
	polygon = clip_to_plane(polygon, [](const vec4& v) { return v.xyzw.w + v.xyzw.y; });
	polygon = clip_to_plane(polygon, [](const vec4& v) { return v.xyzw.w - v.xyzw.y; });

	if (polygon.count < 3) {
		return 0.0f;
	}

	float double_area = 0.0f;
	for (size_t i = 0; i < polygon.count; ++i) {
		const auto& a = polygon.corners[i].xyzw;
		const auto& b = polygon.corners[(i + 1) % polygon.count].xyzw;
		double_area += (a.x / a.w) * (b.y / b.w) - (b.x / b.w) * (a.y / a.w);
	}

	// The screen is 2 x 2 units in normalized device coordinates.
	return std::fabs(double_area) * 0.5f / 4.0f;
}
