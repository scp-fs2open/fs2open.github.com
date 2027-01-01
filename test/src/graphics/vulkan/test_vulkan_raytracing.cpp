#include <gtest/gtest.h>
#include <math/vecmat.h>
#include <graphics/vulkan/VulkanConvert.h>
#include <graphics/vulkan/VulkanRaytracing.h>
#include <bmpman/bmpman.h>
#include <model/model.h>
#include <model/modelrender.h>

#include "util/FSTestFixture.h"

// Regression test for a bug where toVkTransform() used the FS2Open orientation
// matrix directly (world-to-local convention) instead of its transpose
// (local-to-world), producing acceleration-structure instances rotated
// incorrectly relative to their rasterized counterparts. An identity-oriented
// object can't distinguish the two conventions (M == M^T), so this uses a
// non-identity rotation matrix deliberately.
TEST(VulkanRaytracingTransform, MatchesLocalToWorldConvention)
{
	// rvec=(0,0,1), uvec=(0,1,0), fvec=(-1,0,0) -- an orthonormal, proper
	// (determinant +1) rotation matrix that is not its own transpose.
	matrix orient = {{{{{{0.0f, 0.0f, 1.0f}}}, {{{0.0f, 1.0f, 0.0f}}}, {{{-1.0f, 0.0f, 0.0f}}}}}};
	vec3d pos = {{{10.0f, 20.0f, 30.0f}}};
	vec3d local = {{{1.0f, 2.0f, 3.0f}}};

	// Ground truth: FS2Open's own local-to-world rotation, vm_vec_unrotate,
	// plus the translation.
	vec3d expectedWorld;
	vm_vec_unrotate(&expectedWorld, &local, &orient);
	vm_vec_add2(&expectedWorld, &pos);

	vk::TransformMatrixKHR vkTransform = graphics::vulkan::toVkTransform(orient, pos);

	// Apply the row-major 3x4 VkTransformMatrixKHR the same way the GPU would:
	// world = M*local + T.
	float worldX = vkTransform.matrix[0][0] * local.xyz.x + vkTransform.matrix[0][1] * local.xyz.y +
		vkTransform.matrix[0][2] * local.xyz.z + vkTransform.matrix[0][3];
	float worldY = vkTransform.matrix[1][0] * local.xyz.x + vkTransform.matrix[1][1] * local.xyz.y +
		vkTransform.matrix[1][2] * local.xyz.z + vkTransform.matrix[1][3];
	float worldZ = vkTransform.matrix[2][0] * local.xyz.x + vkTransform.matrix[2][1] * local.xyz.y +
		vkTransform.matrix[2][2] * local.xyz.z + vkTransform.matrix[2][3];

	EXPECT_NEAR(expectedWorld.xyz.x, worldX, 0.0001f);
	EXPECT_NEAR(expectedWorld.xyz.y, worldY, 0.0001f);
	EXPECT_NEAR(expectedWorld.xyz.z, worldZ, 0.0001f);
}

using graphics::vulkan::planBlasScratch;
using graphics::vulkan::rtVisibleTextureMaps;

TEST(VulkanRaytracingScene, ScratchRangesAreAlignedAndSeparate)
{
	const auto plan = planBlasScratch({100, 256, 1}, 256, 100000);
	EXPECT_EQ(plan.offsets, (SCP_vector<uint64_t>{0, 256, 512}));
	EXPECT_EQ(plan.batchStarts, (SCP_vector<size_t>{0}));
	EXPECT_EQ(plan.size, 768u);
}

TEST(VulkanRaytracingScene, ScratchBatchesStartAgainAtZero)
{
	const auto plan = planBlasScratch({256, 256, 256}, 256, 512);
	EXPECT_EQ(plan.offsets, (SCP_vector<uint64_t>{0, 256, 0}));
	EXPECT_EQ(plan.batchStarts, (SCP_vector<size_t>{0, 2}));
	EXPECT_EQ(plan.size, 512u);
}

TEST(VulkanRaytracingScene, LargeBuildGetsItsOwnBatch)
{
	const auto plan = planBlasScratch({256, 4096, 256}, 256, 512);
	EXPECT_EQ(plan.offsets, (SCP_vector<uint64_t>{0, 0, 0}));
	EXPECT_EQ(plan.batchStarts, (SCP_vector<size_t>{0, 1, 2}));
	EXPECT_EQ(plan.size, 4096u);

	EXPECT_TRUE(planBlasScratch({}, 256, 512).batchStarts.empty());
}

TEST(VulkanRaytracingScene, VertexLayoutUsesSixBitsPerField)
{
	// The layout of interp_vertex in modelinterp.cpp
	const uint32_t packed = graphics::vulkan::packVertexLayout(52, 0, 8, 20, 40);
	EXPECT_EQ(packed & 63u, 13u);
	EXPECT_EQ((packed >> 6) & 63u, 0u);
	EXPECT_EQ((packed >> 12) & 63u, 2u);
	EXPECT_EQ((packed >> 18) & 63u, 5u);
	EXPECT_EQ((packed >> 24) & 63u, 10u);
}

// The offsets that std430 gives to RtGeometryRecord in rt-scene.sdr
TEST(VulkanRaytracingScene, RecordMatchesTheShaderLayout)
{
	using graphics::vulkan::RtGeometryRecord;
	EXPECT_EQ(offsetof(RtGeometryRecord, indexAddress), 8u);
	EXPECT_EQ(offsetof(RtGeometryRecord, flags), 16u);
	EXPECT_EQ(offsetof(RtGeometryRecord, vertexLayout), 20u);
	EXPECT_EQ(offsetof(RtGeometryRecord, color), 24u);
	EXPECT_EQ(offsetof(RtGeometryRecord, textures), 28u);
	EXPECT_EQ(offsetof(RtGeometryRecord, teamBase), 52u);
	EXPECT_EQ(offsetof(RtGeometryRecord, teamStripe), 64u);
	EXPECT_EQ(sizeof(RtGeometryRecord), 80u);
}

// The alpha test of a ray must include PCX and DXT1 textures, for which bm_has_alpha_channel() is false
TEST(VulkanRaytracingScene, AlphaTestFollowsTheUploadedFormat)
{
	using graphics::vulkan::textureCanBeTransparent;
	EXPECT_TRUE(textureCanBeTransparent(vk::Format::eB8G8R8A8Unorm, 32));
	EXPECT_TRUE(textureCanBeTransparent(vk::Format::eA1R5G5B5UnormPack16, 16));
	EXPECT_TRUE(textureCanBeTransparent(vk::Format::eBc1RgbaUnormBlock, 24));
	EXPECT_TRUE(textureCanBeTransparent(vk::Format::eBc3UnormBlock, 32));

	EXPECT_FALSE(textureCanBeTransparent(vk::Format::eB8G8R8A8Unorm, 24));
	EXPECT_FALSE(textureCanBeTransparent(vk::Format::eR8Unorm, 8));
	EXPECT_FALSE(textureCanBeTransparent(vk::Format::eEtc2R8G8B8UnormBlock, 24));
}

class VulkanRaytracingVisibilityTest : public test::FSTestFixture {
  public:
	VulkanRaytracingVisibilityTest() : test::FSTestFixture(test::INIT_CFILE | test::INIT_GRAPHICS) {}
};

TEST_F(VulkanRaytracingVisibilityTest, FollowsTheRasterShadowRule)
{
	std::array<uint32_t, 16> pixels{};
	const auto makeBitmap = [&] { return bm_create(32, 4, 4, pixels.data()); };

	auto pm = std::make_unique<polymodel>();
	vertex_buffer buffer;
	for (const int texture : {0, 1, 2, 3, 63}) {
		buffer_data bucket;
		bucket.n_verts = 3;
		bucket.texture = texture;
		buffer.tex_buf.push_back(bucket);
	}
	for (const int texture : {0, 1, 3, 63}) {
		pm->maps[texture].textures[TM_BASE_TYPE].SetTexture(makeBitmap());
	}
	pm->maps[2].textures[TM_BASE_TYPE].SetTexture(-1);
	pm->maps[1].is_transparent = true;
	const uint64_t last = uint64_t{1} << 63;

	model_render_params params;
	EXPECT_EQ(rtVisibleTextureMaps(pm.get(), buffer, params), 1u | (1u << 3) | last);

	auto replacements = std::make_shared<model_texture_replace>();
	replacements->reference(0 * TM_NUM_TYPES + TM_BASE_TYPE, REPLACE_WITH_INVISIBLE);
	replacements->reference(2 * TM_NUM_TYPES + TM_BASE_TYPE, makeBitmap());
	params.set_replacement_textures(replacements);
	EXPECT_EQ(rtVisibleTextureMaps(pm.get(), buffer, params), (1u << 2) | (1u << 3) | last);

	// The fade of an object does not change its shadow
	params.set_alpha_mult(0.5f);
	EXPECT_EQ(rtVisibleTextureMaps(pm.get(), buffer, params), (1u << 2) | (1u << 3) | last);

	buffer.tex_buf.back().n_verts = 0;
	EXPECT_EQ(rtVisibleTextureMaps(pm.get(), buffer, params), (1u << 2) | (1u << 3));
}
