#include "graphics/2d.h"
#include "graphics/matrix.h"
#include "math/vecmat.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>

namespace {

struct camera {
	vec3d position;
	matrix orient;
};

camera make_camera(const vec3d& position, float pitch, float heading)
{
	camera result{position, vmd_identity_matrix};
	angles turn = {pitch, 0.0f, heading};
	vm_angles_2_matrix(&result.orient, &turn);
	return result;
}

// The view space looks along -z
void capture(const camera& cam)
{
	const auto& axes = cam.orient.vec;
	const std::array<vec3d, 3> rows = {axes.rvec, axes.uvec, vmd_zero_vector - axes.fvec};
	vm_matrix4_set_identity(&gr_view_matrix);
	for (int row = 0; row < 3; ++row) {
		for (int column = 0; column < 3; ++column) {
			gr_view_matrix.a1d[column * 4 + row] = rows[row].a1d[column];
		}
		gr_view_matrix.a1d[12 + row] = -vm_vec_dot(&rows[row], &cam.position);
	}
	gr_capture_scene_camera(cam.position);
}

// The x and y position in the image of a camera, in double precision, from -1 to 1
std::array<double, 2> project(const camera& cam, const std::array<double, 3>& offset)
{
	const auto dot = [&offset](const vec3d& axis) {
		return offset[0] * axis.xyz.x + offset[1] * axis.xyz.y + offset[2] * axis.xyz.z;
	};
	const double depth = dot(cam.orient.vec.fvec);
	return {gr_projection_matrix.a1d[0] * dot(cam.orient.vec.rvec) / depth,
		gr_projection_matrix.a1d[5] * dot(cam.orient.vec.uvec) / depth};
}

// The error of gr_get_view_reprojection() in pixels of an image with a width of 1920, for a point that does not move
double reprojection_error(const vec3d& origin, float distance)
{
	vm_matrix4_set_identity(&gr_projection_matrix);
	gr_projection_matrix.a1d[0] = 1.0f;
	gr_projection_matrix.a1d[5] = 1.5f;
	gr_projection_matrix.a1d[10] = -1.0f;
	gr_projection_matrix.a1d[11] = -1.0f;
	gr_projection_matrix.a1d[14] = -1.0f;
	gr_projection_matrix.a1d[15] = 0.0f;

	const camera last = make_camera(origin, 0.2f, 0.5f);
	const camera current = make_camera(origin + vm_vec_new(0.5f, -0.25f, 1.0f), 0.21f, 0.52f);
	capture(last);
	capture(current);

	matrix4 reprojection;
	float viewport[4];
	EXPECT_TRUE(gr_get_view_reprojection(gr_view_matrix, &reprojection, viewport));

	const vec4 point = {{{0.2f * distance, -0.1f * distance, -distance, 1.0f}}};
	vec4 clip;
	vm_vec_transform(&clip, &point, &reprojection);

	std::array<double, 3> offset; // to the last camera
	for (int i = 0; i < 3; ++i) {
		const auto& axes = current.orient.vec;
		offset[i] = static_cast<double>(point.xyzw.x) * axes.rvec.a1d[i] +
			static_cast<double>(point.xyzw.y) * axes.uvec.a1d[i] - static_cast<double>(point.xyzw.z) * axes.fvec.a1d[i] +
			(static_cast<double>(current.position.a1d[i]) - last.position.a1d[i]);
	}
	const auto expected = project(last, offset);
	return 960.0 * std::hypot(clip.xyzw.x / static_cast<double>(clip.xyzw.w) - expected[0],
		clip.xyzw.y / static_cast<double>(clip.xyzw.w) - expected[1]);
}

} // namespace

TEST(MatrixTest, ViewReprojectionIsExactFarFromTheOrigin)
{
	for (const float distance : {2.0f, 20.0f, 200.0f, 2000.0f}) {
		EXPECT_LT(reprojection_error(vmd_zero_vector, distance), 0.002) << distance;
		EXPECT_LT(reprojection_error(vm_vec_new(30000.0f, 20000.0f, 30000.0f), distance), 0.002) << distance;
	}
}
