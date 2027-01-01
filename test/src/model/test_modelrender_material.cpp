#include <gtest/gtest.h>

#include "bmpman/bmpman.h"
#include "globalincs/systemvars.h"
#include "graphics/material.h"
#include "model/model.h"
#include "model/modelrender.h"
#include "object/object_flags.h"
#include "prop/prop_flags.h"
#include "ship/ship_flags.h"
#include "weapon/weapon_flags.h"

#include "util/FSTestFixture.h"

#include <algorithm>
#include <array>
#include <memory>

namespace {

constexpr int TMAP = 1;

int slot(int map_type) { return TMAP * TM_NUM_TYPES + map_type; }

} // namespace

class ModelMaterialResolveTest : public test::FSTestFixture {
  public:
	ModelMaterialResolveTest() : test::FSTestFixture(test::INIT_CFILE | test::INIT_GRAPHICS) {}

  protected:
	void SetUp() override
	{
		test::FSTestFixture::SetUp();

		m_savedDetail = Detail;
		Detail.lighting = 4;
		Detail.detail_distance = 0;

		m_model = std::make_unique<polymodel>();
		m_model->n_textures = TMAP + 1;
		for (int i = 0; i < TM_NUM_TYPES; ++i) {
			m_textures[i] = makeBitmap();
			m_model->maps[TMAP].textures[i].SetTexture(m_textures[i]);
		}
	}

	void TearDown() override
	{
		m_model.reset();
		Detail = m_savedDetail;

		test::FSTestFixture::TearDown();
	}

	int makeBitmap()
	{
		return bm_create(32, 4, 4, m_pixels.data());
	}

	bool resolve() { return model_render_resolve_material(&m_material, &m_params, m_model.get(), TMAP, m_context); }

	void expectModelTextures(std::initializer_list<int> missing = {})
	{
		for (int i = 0; i < TM_NUM_TYPES; ++i) {
			const bool is_missing = std::find(missing.begin(), missing.end(), i) != missing.end();
			EXPECT_EQ(m_material.get_texture_map(i), is_missing ? -1 : m_textures[i]) << "map type " << i;
		}
	}

	std::array<uint32_t, 16> m_pixels{};
	std::array<int, TM_NUM_TYPES> m_textures{};
	std::unique_ptr<polymodel> m_model;
	model_material m_material;
	model_render_params m_params;
	model_material_context m_context;
	detail_levels m_savedDetail{};
};

TEST_F(ModelMaterialResolveTest, UsesTheTexturesOfTheModel)
{
	ASSERT_TRUE(resolve());
	expectModelTextures();
	EXPECT_EQ(m_material.get_blend_mode(), ALPHA_BLEND_NONE);
	EXPECT_EQ(m_material.get_depth_mode(), ZBUFFER_TYPE_FULL);
}

TEST_F(ModelMaterialResolveTest, ReplacementTexturesHavePriority)
{
	const int base = makeBitmap();
	const int normal = makeBitmap();
	auto replacements = std::make_shared<model_texture_replace>();
	replacements->reference(slot(TM_BASE_TYPE), base);
	replacements->reference(slot(TM_NORMAL_TYPE), normal);
	m_params.set_replacement_textures(replacements);
	m_params.set_base_texture_override(makeBitmap());

	ASSERT_TRUE(resolve());
	EXPECT_EQ(m_material.get_texture_map(TM_BASE_TYPE), base);
	EXPECT_EQ(m_material.get_texture_map(TM_NORMAL_TYPE), normal);
	EXPECT_EQ(m_material.get_texture_map(TM_GLOW_TYPE), m_textures[TM_GLOW_TYPE]);
}

TEST_F(ModelMaterialResolveTest, InvisibleReplacementHidesTheGeometry)
{
	auto replacements = std::make_shared<model_texture_replace>();
	replacements->reference(slot(TM_BASE_TYPE), REPLACE_WITH_INVISIBLE);
	m_params.set_replacement_textures(replacements);

	EXPECT_FALSE(resolve());
}

TEST_F(ModelMaterialResolveTest, BaseTextureOverrideDoesNotChangeTheModel)
{
	const int species_texture = makeBitmap();
	m_params.set_base_texture_override(species_texture);

	ASSERT_TRUE(resolve());
	EXPECT_EQ(m_material.get_texture_map(TM_BASE_TYPE), species_texture);
	EXPECT_EQ(m_material.get_texture_map(TM_GLOW_TYPE), m_textures[TM_GLOW_TYPE]);
	EXPECT_EQ(m_model->maps[TMAP].textures[TM_BASE_TYPE].GetTexture(), m_textures[TM_BASE_TYPE]);

	m_params.set_base_texture_override(-1);
	EXPECT_FALSE(resolve());
}

TEST_F(ModelMaterialResolveTest, MissingBaseTextureHidesTheGeometry)
{
	m_model->maps[TMAP].textures[TM_BASE_TYPE].SetTexture(-1);
	EXPECT_FALSE(resolve());

	m_params.set_flags(MR_NO_TEXTURING);
	EXPECT_TRUE(resolve());
}

TEST_F(ModelMaterialResolveTest, LowDetailLevelsHaveFewerTextures)
{
	m_context.detail_level = 2;
	ASSERT_TRUE(resolve());
	expectModelTextures({TM_NORMAL_TYPE, TM_HEIGHT_TYPE, TM_AMBIENT_TYPE, TM_MISC_TYPE});

	Detail.detail_distance = 3;
	ASSERT_TRUE(resolve());
	expectModelTextures();
}

TEST_F(ModelMaterialResolveTest, FlagsRemoveTextures)
{
	m_params.set_flags(MR_NO_GLOWMAPS);
	m_params.set_debug_flags(MR_DEBUG_NO_SPEC | MR_DEBUG_NO_NORMAL);
	ASSERT_TRUE(resolve());
	expectModelTextures({TM_GLOW_TYPE, TM_SPECULAR_TYPE, TM_NORMAL_TYPE});
}

TEST_F(ModelMaterialResolveTest, ThrusterUsesOnlyItsOwnBitmap)
{
	mst_info thruster;
	thruster.primary_bitmap = makeBitmap();
	thruster.length.xyz.z = 1.0f;
	m_params.set_thruster_info(thruster);
	m_context.thruster = true;

	ASSERT_TRUE(resolve());
	EXPECT_EQ(m_material.get_texture_map(TM_BASE_TYPE), thruster.primary_bitmap);
	EXPECT_EQ(m_material.get_texture_map(TM_GLOW_TYPE), -1);
	EXPECT_NE(m_material.get_depth_mode(), ZBUFFER_TYPE_FULL);

	thruster.primary_bitmap = -1;
	m_params.set_thruster_info(thruster);
	EXPECT_FALSE(resolve());
}

TEST_F(ModelMaterialResolveTest, TransparentGeometryIsBlended)
{
	m_context.transparent_buffer = true;
	ASSERT_TRUE(resolve());
	EXPECT_NE(m_material.get_depth_mode(), ZBUFFER_TYPE_FULL);
	EXPECT_NE(m_material.get_blend_mode(), ALPHA_BLEND_NONE);
}

template <typename T>
class ModelObjectFlagsTest : public ::testing::Test {};

using ObjectFlagTypes = ::testing::
	Types<Ship::Ship_Flags, Prop::Prop_Flags, Weapon::Weapon_Flags, Object::Raw_Pof_Flags>;
TYPED_TEST_SUITE(ModelObjectFlagsTest, ObjectFlagTypes);

TYPED_TEST(ModelObjectFlagsTest, EachFlagHasItsOwnEffect)
{
	struct {
		TypeParam flag;
		uint64_t render_flags;
		uint debug_flags;
	} const cases[] = {
		{TypeParam::Render_without_light, MR_NO_LIGHTING, 0},
		{TypeParam::Glowmaps_disabled, MR_NO_GLOWMAPS, 0},
		{TypeParam::Render_full_detail, MR_FULL_DETAIL, 0},
		{TypeParam::Draw_as_wireframe, MR_SHOW_OUTLINE_HTL | MR_NO_POLYS | MR_NO_TEXTURING, 0},
		{TypeParam::Render_without_diffuse, 0, MR_DEBUG_NO_DIFFUSE},
		{TypeParam::Render_without_glowmap, 0, MR_DEBUG_NO_GLOW},
		{TypeParam::Render_without_normalmap, 0, MR_DEBUG_NO_NORMAL},
		{TypeParam::Render_without_ambientmap, 0, MR_DEBUG_NO_AMBIENT},
		{TypeParam::Render_without_specmap, 0, MR_DEBUG_NO_SPEC},
		{TypeParam::Render_without_reflectmap, 0, MR_DEBUG_NO_REFLECT},
	};

	for (const auto& test_case : cases) {
		flagset<TypeParam> flags;
		flags.set(test_case.flag);

		model_render_params params;
		params.set_flags(MR_IS_ASTEROID);
		model_render_add_object_flags(&params, flags);

		EXPECT_EQ(params.get_model_flags(), MR_IS_ASTEROID | test_case.render_flags);
		EXPECT_EQ(params.get_debug_flags(), test_case.debug_flags);
	}
}
