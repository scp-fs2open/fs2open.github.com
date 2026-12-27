#include <gtest/gtest.h>

#include "nebula/poof_overdraw.h"

namespace {

constexpr float NEAR_W = 1.0f;

vec4 clip(float x, float y, float w)
{
	vec4 v;
	v.xyzw.x = x;
	v.xyzw.y = y;
	v.xyzw.z = 0.0f;
	v.xyzw.w = w;
	return v;
}

// A quad that faces the camera, from -half to +half around (x, y), at the depth w
float facing_quad(float x, float y, float half, float w)
{
	const vec4 corners[4] = {clip(x + half, y + half, w),
		clip(x - half, y + half, w),
		clip(x - half, y - half, w),
		clip(x + half, y - half, w)};
	return quad_screen_coverage(corners, NEAR_W);
}

} // namespace

TEST(PoofOverdraw, quad_inside_the_screen)
{
	// The quad is 1 x 1 on a screen of 2 x 2.
	EXPECT_NEAR(facing_quad(0.0f, 0.0f, 5.0f, 10.0f), 0.25f, 1e-5f);
}

TEST(PoofOverdraw, large_quad_covers_the_screen_once)
{
	EXPECT_NEAR(facing_quad(0.0f, 0.0f, 500.0f, 10.0f), 1.0f, 1e-5f);
}

TEST(PoofOverdraw, quad_at_the_screen_corner_is_clipped)
{
	EXPECT_NEAR(facing_quad(10.0f, 10.0f, 5.0f, 10.0f), 0.0625f, 1e-5f);
}

TEST(PoofOverdraw, invisible_quads_have_no_coverage)
{
	EXPECT_FLOAT_EQ(facing_quad(100.0f, 0.0f, 5.0f, 10.0f), 0.0f);  // to the right of the screen
	EXPECT_FLOAT_EQ(facing_quad(0.0f, 0.0f, 5.0f, -10.0f), 0.0f);   // behind the camera
	EXPECT_FLOAT_EQ(facing_quad(0.0f, 0.0f, 5.0f, 0.5f), 0.0f);     // in front of the near plane
}

TEST(PoofOverdraw, quad_through_the_camera_plane)
{
	// A floor at y = -1 that goes from behind the camera to the depth 100. On the screen, it goes from the bottom edge
	// (y = -1 at the depth 1) to y = -0.01.
	const vec4 corners[4] = {clip(1000.0f, -1.0f, 100.0f),
		clip(-1000.0f, -1.0f, 100.0f),
		clip(-1000.0f, -1.0f, -100.0f),
		clip(1000.0f, -1.0f, -100.0f)};
	EXPECT_NEAR(quad_screen_coverage(corners, NEAR_W), 0.99f / 2.0f, 1e-4f);
}

TEST(PoofOverdraw, corner_order_does_not_change_the_result)
{
	const vec4 corners[4] = {clip(5.0f, -5.0f, 10.0f),
		clip(-5.0f, -5.0f, 10.0f),
		clip(-5.0f, 5.0f, 10.0f),
		clip(5.0f, 5.0f, 10.0f)};
	EXPECT_NEAR(quad_screen_coverage(corners, NEAR_W), 0.25f, 1e-5f);
}
