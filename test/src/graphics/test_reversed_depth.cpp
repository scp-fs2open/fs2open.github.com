#include "graphics/2d.h"
#include "graphics/matrix.h"
#include "graphics/shadows.h"

#include <gtest/gtest.h>

#include <cmath>

// not in a header; defined in shadows.cpp
void shadows_construct_light_proj(light_frustum_info* shadow_data);

namespace {
// the depth buffer value of a clip space position, for the clip range in use
float window_depth(float clip_z, float clip_w)
{
	const float ndc = clip_z / clip_w;
	return Gr_clip_depth_zero_to_one ? ndc : ndc * 0.5f + 0.5f;
}

float depth_at_distance(float distance)
{
	return window_depth(gr_projection_matrix.a1d[10] * -distance + gr_projection_matrix.a1d[14], distance);
}

// runs each test with clip space depth from 0 to 1 and, as on OpenGL without clip control, from -1 to 1
class ReversedDepth : public ::testing::TestWithParam<bool> {
  protected:
	void SetUp() override
	{
		saved_range = Gr_clip_depth_zero_to_one;
		saved_viewport = gr_screen.gf_set_viewport;
		saved_matrix = gr_projection_matrix;
		Gr_clip_depth_zero_to_one = GetParam();
		gr_screen.gf_set_viewport = [](int, int, int, int) {};
	}
	void TearDown() override
	{
		Gr_clip_depth_zero_to_one = saved_range;
		gr_screen.gf_set_viewport = saved_viewport;
		gr_projection_matrix = saved_matrix;
	}

	bool saved_range = false;
	decltype(gr_screen.gf_set_viewport) saved_viewport;
	matrix4 saved_matrix{};
};
} // namespace

// The shaders turn depth into a distance with one formula, whichever clip range is in use
TEST_P(ReversedDepth, DepthGivesTheDistanceBack)
{
	const float z_near = 1.0f;
	const float z_far = 1e6f;
	gr_set_proj_matrix(0.75f, 1.6f, z_near, z_far);
	for (float distance : {1.0f, 10.0f, 1e3f, 2e4f}) {
		// from -1 to 1 the far end keeps only about 7 digits of 1 - depth
		const float tolerance = GetParam() ? distance * 1e-3f : distance * 2e-2f;
		const float depth = depth_at_distance(distance);
		EXPECT_NEAR(z_near * z_far / (z_near + depth * (z_far - z_near)), distance, tolerance);
	}
}

TEST_P(ReversedDepth, ShadowMapsStoreTheNearestAsOne)
{
	light_frustum_info info{};
	info.min.xyz = {-50.0f, -50.0f, 10.0f};
	info.max.xyz = {50.0f, 50.0f, 500.0f};
	shadows_construct_light_proj(&info);

	const auto depth = [&info](float z) {
		return window_depth(info.proj_matrix.a1d[10] * z + info.proj_matrix.a1d[14], 1.0f);
	};
	EXPECT_NEAR(depth(-10.0f), 1.0f, 1e-5f);
	EXPECT_NEAR(depth(-500.0f), GR_FAR_DEPTH, 1e-5f);
}

INSTANTIATE_TEST_SUITE_P(BothClipRanges, ReversedDepth, ::testing::Bool());

// two surfaces half a meter apart, 20 km away, are one value in a 24-bit buffer
TEST(ReversedDepthPrecision, SeparatesDistantSurfaces)
{
	const bool saved_range = Gr_clip_depth_zero_to_one;
	const auto saved_viewport = gr_screen.gf_set_viewport;
	const matrix4 saved_matrix = gr_projection_matrix;
	Gr_clip_depth_zero_to_one = true;
	gr_screen.gf_set_viewport = [](int, int, int, int) {};

	gr_set_proj_matrix(0.75f, 1.6f, 1.0f, 1e6f);
	EXPECT_GT(depth_at_distance(20000.0f), depth_at_distance(20000.5f));

	Gr_clip_depth_zero_to_one = saved_range;
	gr_screen.gf_set_viewport = saved_viewport;
	gr_projection_matrix = saved_matrix;
}
