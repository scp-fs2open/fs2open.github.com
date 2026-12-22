#include <gtest/gtest.h>

#include "bmpman/bmpman.h"
#include "model/modelmaterial.h"
#include "osapi/dialogs.h"
#include "util/FSTestFixture.h"

class ModelMaterialTest : public test::FSTestFixture {
 public:
	ModelMaterialTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS)
	{
		pushModDir("model");
		pushModDir("materials");
	}

 protected:
	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		texture_material_init();
	}
};

class ModelMaterialNormalColorTest : public test::FSTestFixture {
 public:
	ModelMaterialNormalColorTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("model");
		pushModDir("material_normal_color");
	}
};

TEST_F(ModelMaterialTest, reflect_color_has_gloss)
{
	auto def = texture_material_find_real("hull_red");
	ASSERT_NE(def, nullptr);

	const auto& reflect = def->maps[TM_SPEC_GLOSS_TYPE];
	EXPECT_TRUE(reflect.has_color);
	EXPECT_FLOAT_EQ(reflect.ColorAlpha(TM_SPEC_GLOSS_TYPE), 0.2f);
	EXPECT_FLOAT_EQ(def->maps[TM_BASE_TYPE].ColorAlpha(TM_BASE_TYPE), 1.0f);

	// the gloss goes into the alpha of the bitmap, and colors with a different alpha do not share a bitmap
	const int handle = model_get_shared_color_bitmap(reflect.color, 0.2f);
	EXPECT_NE(handle, model_get_shared_color_bitmap(reflect.color, 1.0f));

	vec3d rgb;
	float alpha;
	ASSERT_TRUE(model_get_bitmap_color(handle, &rgb, &alpha));
	EXPECT_FLOAT_EQ(rgb.xyz.x, 0.0f);
	EXPECT_FLOAT_EQ(rgb.xyz.z, 1.0f);
	EXPECT_FLOAT_EQ(alpha, 0.2f);
	EXPECT_FALSE(model_get_bitmap_color(-1));
}

TEST_F(ModelMaterialTest, plain_replacement_removes_material_replacement)
{
	model_texture_replace replace;
	const int plain = model_create_color_bitmap(vmd_zero_vector);
	const int own_ao = model_create_color_bitmap(vmd_z_vector);
	ASSERT_GE(plain, 0);

	// the material writes all slots of the second model texture
	const int base = TM_NUM_TYPES;
	texture_material_apply_replacement(replace, 1, TM_BASE_TYPE, "hull_red", -1);
	EXPECT_GE(replace[base + TM_BASE_TYPE], 0);
	EXPECT_GE(replace[base + TM_GLOW_TYPE], 0);
	EXPECT_TRUE(replace.scalars[base + TM_GLOW_TYPE].IsActive());
	EXPECT_EQ(replace[base + TM_NORMAL_TYPE], REPLACE_WITH_NO_MAP);
	EXPECT_EQ(replace[TM_BASE_TYPE], -1);

	// a plain replacement of one map stays, and the other maps of the material go away with its diffuse map
	texture_material_apply_replacement(replace, 1, TM_AMBIENT_TYPE, "own-ao", own_ao);
	texture_material_apply_replacement(replace, 1, TM_BASE_TYPE, "hull", plain);
	EXPECT_EQ(replace[base + TM_BASE_TYPE], plain);
	EXPECT_EQ(replace[base + TM_GLOW_TYPE], -1);
	EXPECT_FALSE(replace.scalars[base + TM_GLOW_TYPE].IsActive());
	EXPECT_EQ(replace[base + TM_NORMAL_TYPE], -1);
	EXPECT_EQ(replace[base + TM_AMBIENT_TYPE], own_ao);
}

TEST_F(ModelMaterialTest, replacement_names_of_a_material)
{
	// what the model loader makes for a texture with this material
	auto def = texture_material_find_real("hull_red");
	ASSERT_NE(def, nullptr);
	texture_map tmap;
	tmap.name = tmap.mat_name = def->name;
	for (int type : { TM_BASE_TYPE, TM_GLOW_TYPE, TM_SPEC_GLOSS_TYPE })
		tmap.textures[type].LoadColor(def->maps[type].color, def->maps[type].ColorAlpha(type));

	EXPECT_EQ(texture_material_get_replace_name(tmap, TM_BASE_TYPE), "hull_red");
	EXPECT_EQ(texture_material_get_replace_name(tmap, TM_GLOW_TYPE), "hull_red-glow");
	EXPECT_EQ(texture_material_get_replace_name(tmap, TM_NORMAL_TYPE), "");

	// each name finds its slot again
	EXPECT_EQ(tmap.FindTexture("hull_red"), TM_BASE_TYPE);
	EXPECT_EQ(tmap.FindTexture("Hull_Red-Glow"), TM_GLOW_TYPE);
	EXPECT_EQ(tmap.FindTexture("hull_red-reflect"), TM_SPEC_GLOSS_TYPE);
	EXPECT_EQ(tmap.FindTexture("hull_red-normal"), -1);

	tmap.PageOut(true);
}

TEST_F(ModelMaterialNormalColorTest, normal_slot_rejects_color)
{
	EXPECT_ANY_THROW(texture_material_init());
}
