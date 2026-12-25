#include <gtest/gtest.h>

#include "bmpman/bmpman.h"
#include "cmdline/cmdline.h"
#include "io/timer.h"
#include "math/curve.h"
#include "model/modelmaterial.h"
#include "model/scalar_curve.h"
#include "osapi/dialogs.h"
#include "util/FSTestFixture.h"
#include "util/test_util.h"

namespace {

// Timestamps change only at the start of a frame
void advanceTime(float seconds)
{
	timestamp_adjust_seconds(seconds, TIMER_DIRECTION::FORWARD);
	timer_start_frame();
}

// Read the materials without the unit test mode, so that a warning goes to the log and the parser continues
void initMaterialsWithWarnings()
{
	const bool saved_unittests = running_unittests;
	const bool saved_noninteractive = Cmdline_noninteractive;
	running_unittests = false;
	Cmdline_noninteractive = true;
	EXPECT_NO_THROW(texture_material_init());
	running_unittests = saved_unittests;
	Cmdline_noninteractive = saved_noninteractive;
}

} // namespace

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
		curves_init();
		texture_material_init();
	}
	void TearDown() override
	{
		Curves.clear();
		test::FSTestFixture::TearDown();
	}
};

// Has the built-in curves, but does not read the materials
class ModelMaterialCurveErrorTest : public test::FSTestFixture {
 public:
	explicit ModelMaterialCurveErrorTest(const char* mod) : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("model");
		pushModDir(mod);
	}

 protected:
	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		curves_init();
	}
	void TearDown() override
	{
		Curves.clear();
		test::FSTestFixture::TearDown();
	}
};

class ModelMaterialPatternAndCurveTest : public ModelMaterialCurveErrorTest {
 public:
	ModelMaterialPatternAndCurveTest() : ModelMaterialCurveErrorTest("material_pattern_and_curve") {}
};

class ModelMaterialUnknownCurveTest : public ModelMaterialCurveErrorTest {
 public:
	ModelMaterialUnknownCurveTest() : ModelMaterialCurveErrorTest("material_unknown_curve") {}
};

class ModelMaterialNormalColorTest : public test::FSTestFixture {
 public:
	ModelMaterialNormalColorTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("model");
		pushModDir("material_normal_color");
	}
};

class ModelMaterialOtherModTest : public test::FSTestFixture {
 public:
	ModelMaterialOtherModTest() : test::FSTestFixture(INIT_CFILE)
	{
		// the first mod has the highest priority
		pushModDir("model");
		pushModDir("material_other_mod");
		pushModDir("lower_mod");
	}
};

class ModelMaterialUnknownTextTest : public test::FSTestFixture {
 public:
	ModelMaterialUnknownTextTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("model");
		pushModDir("material_unknown_text");
	}
};

class ModelMaterialDuplicateSlotTest : public test::FSTestFixture {
 public:
	ModelMaterialDuplicateSlotTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("model");
		pushModDir("material_duplicate_slot");
	}
};

// Turns off the optional maps, as the command line does, and restores the settings after the test
class ModelMaterialDisabledMapsTest : public ModelMaterialTest {
	const int m_glow = Cmdline_glow;
	const int m_spec = Cmdline_spec;
	const int m_normal = Cmdline_normal;
	const int m_height = Cmdline_height;

 protected:
	void SetUp() override
	{
		ModelMaterialTest::SetUp();
		Cmdline_glow = Cmdline_spec = Cmdline_normal = Cmdline_height = 0;
	}
	void TearDown() override
	{
		Cmdline_glow = m_glow;
		Cmdline_spec = m_spec;
		Cmdline_normal = m_normal;
		Cmdline_height = m_height;
		ModelMaterialTest::TearDown();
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
	EXPECT_EQ(replace[base + TM_NORMAL_TYPE], REPLACE_WITH_INVISIBLE);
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
	DEBUG_TEST();

	EXPECT_THROW(texture_material_init(), os::dialogs::WarningException);
}

TEST_F(ModelMaterialOtherModTest, image_of_a_higher_mod_replaces_the_material)
{
	texture_material_init();

	// the higher mod has only an image, so the texture gets a pseudomaterial
	EXPECT_EQ(texture_material_find_real("new_image"), nullptr);
	EXPECT_NE(texture_material_find("new_image"), nullptr);

	// the image of the higher mod is in a subfolder of data/maps
	EXPECT_EQ(texture_material_find_real("new_sub_image"), nullptr);
	EXPECT_NE(texture_material_find("new_sub_image"), nullptr);

	// the higher mod has only a material
	EXPECT_NE(texture_material_find_real("new_material"), nullptr);

	// the image and the material are in the same mod: loose files, or a loose image and a material in a VP file
	EXPECT_NE(texture_material_find_real("same_mod"), nullptr);
	EXPECT_NE(texture_material_find_real("same_mod_vp"), nullptr);

	// no mod has an image with this name
	EXPECT_NE(texture_material_find_real("no_image"), nullptr);
}

TEST_F(ModelMaterialUnknownTextTest, unknown_text_gives_a_warning)
{
	DEBUG_TEST();

	EXPECT_THROW(texture_material_init(), os::dialogs::WarningException);
}

TEST_F(ModelMaterialUnknownTextTest, unknown_text_keeps_the_valid_slots)
{
	initMaterialsWithWarnings();

	auto def = texture_material_find_real("bad");
	ASSERT_NE(def, nullptr);
	EXPECT_TRUE(def->maps[TM_BASE_TYPE].has_color);
}

TEST_F(ModelMaterialDuplicateSlotTest, duplicate_slot_gives_a_warning)
{
	DEBUG_TEST();

	EXPECT_THROW(texture_material_init(), os::dialogs::WarningException);
}

TEST_F(ModelMaterialTest, slots_can_have_any_order)
{
	auto def = texture_material_find_real("any_order");
	ASSERT_NE(def, nullptr);

	EXPECT_FLOAT_EQ(def->maps[TM_SPEC_GLOSS_TYPE].gloss, 0.4f);
	EXPECT_TRUE(def->maps[TM_HEIGHT_TYPE].has_color);
	EXPECT_EQ(def->maps[TM_NORMAL_TYPE].file, "other_normal");
	EXPECT_TRUE(def->maps[TM_GLOW_TYPE].has_color);
	EXPECT_FLOAT_EQ(def->maps[TM_GLOW_TYPE].glow.intensity, 2.0f);
	EXPECT_TRUE(def->maps[TM_BASE_TYPE].has_color);
	EXPECT_TRUE(def->maps[TM_MISC_TYPE].empty());
}

TEST_F(ModelMaterialDisabledMapsTest, replacement_ignores_disabled_maps)
{
	model_texture_replace replace;
	texture_material_apply_replacement(replace, 0, TM_BASE_TYPE, "any_order", -1);

	EXPECT_GE(replace[TM_BASE_TYPE], 0);
	EXPECT_EQ(replace[TM_GLOW_TYPE], REPLACE_WITH_INVISIBLE);
	EXPECT_EQ(replace[TM_SPEC_GLOSS_TYPE], REPLACE_WITH_INVISIBLE);
	EXPECT_EQ(replace[TM_HEIGHT_TYPE], REPLACE_WITH_INVISIBLE);

	// these files do not exist, so check the setting itself
	EXPECT_FALSE(texture_material_slot_enabled(TM_SPECULAR_TYPE));
	EXPECT_FALSE(texture_material_slot_enabled(TM_NORMAL_TYPE));
	EXPECT_TRUE(texture_material_slot_enabled(TM_AMBIENT_TYPE));

	// the same slots have a map when the settings are on
	Cmdline_glow = Cmdline_spec = Cmdline_height = 1;
	texture_material_apply_replacement(replace, 0, TM_BASE_TYPE, "any_order", -1);
	EXPECT_GE(replace[TM_GLOW_TYPE], 0);
	EXPECT_GE(replace[TM_SPEC_GLOSS_TYPE], 0);
	EXPECT_GE(replace[TM_HEIGHT_TYPE], 0);
}

TEST_F(ModelMaterialTest, replacement_starts_animation)
{
	// the time zero is not a valid start time
	advanceTime(10.0f);

	const int object_time = 60000;
	model_texture_replace replace;
	EXPECT_EQ(replace.GetAnimationTime(0, object_time), object_time);

	// a material starts the animation of its own texture only
	texture_material_apply_replacement(replace, 1, TM_BASE_TYPE, "hull_red", -1);
	EXPECT_LT(replace.GetAnimationTime(TM_NUM_TYPES, object_time), 1000);
	EXPECT_EQ(replace.GetAnimationTime(0, object_time), object_time);

	advanceTime(5.0f);
	EXPECT_GE(replace.GetAnimationTime(TM_NUM_TYPES, object_time), 5000);
	EXPECT_LT(replace.GetAnimationTime(TM_NUM_TYPES, object_time), 6000);

	// a second application starts it again
	texture_material_apply_replacement(replace, 1, TM_BASE_TYPE, "hull_red", -1);
	EXPECT_LT(replace.GetAnimationTime(TM_NUM_TYPES, object_time), 1000);

	// a plain texture goes back to the clock of the object
	const int plain = model_create_color_bitmap(vmd_zero_vector);
	texture_material_apply_replacement(replace, 1, TM_BASE_TYPE, "hull", plain);
	EXPECT_EQ(replace.GetAnimationTime(TM_NUM_TYPES, object_time), object_time);
}

TEST_F(ModelMaterialTest, diffuse_color_can_be_transparent)
{
	auto def = texture_material_find_real("glass");
	ASSERT_NE(def, nullptr);
	EXPECT_FLOAT_EQ(def->maps[TM_BASE_TYPE].color.xyz.z, 0.8f);
	EXPECT_FLOAT_EQ(def->maps[TM_BASE_TYPE].alpha, 0.4f);

	model_texture_replace replace;
	texture_material_apply_replacement(replace, 0, TM_BASE_TYPE, "glass", -1);
	float alpha;
	ASSERT_TRUE(model_get_bitmap_color(replace[TM_BASE_TYPE], nullptr, &alpha));
	EXPECT_FLOAT_EQ(alpha, 0.4f);
	EXPECT_TRUE(model_is_transparent_color(replace[TM_BASE_TYPE]));
	// the renderer uses alpha blending only for a bitmap with an alpha channel
	EXPECT_TRUE(bm_has_alpha_channel(replace[TM_BASE_TYPE]));

	// a color with three values is opaque
	texture_material_apply_replacement(replace, 0, TM_BASE_TYPE, "hull_red", -1);
	EXPECT_FALSE(model_is_transparent_color(replace[TM_BASE_TYPE]));
	EXPECT_FALSE(model_is_transparent_color(-1));

	// the alpha does not change the other slots
	texture_material_slot slot;
	slot.alpha = 0.4f;
	EXPECT_FLOAT_EQ(slot.ColorAlpha(TM_GLOW_TYPE), 1.0f);
	EXPECT_FLOAT_EQ(slot.ColorAlpha(TM_SPEC_GLOSS_TYPE), slot.gloss);
}

TEST(ModelMaterialSlotTest, slot_names)
{
	EXPECT_EQ(texture_material_slot_names().size(), static_cast<size_t>(TM_NUM_TYPES));
	EXPECT_EQ(texture_material_slot_lookup("Diffuse"), TM_BASE_TYPE);
	EXPECT_EQ(texture_material_slot_lookup("reflect"), TM_SPEC_GLOSS_TYPE);
	EXPECT_EQ(texture_material_slot_lookup("AO"), TM_AMBIENT_TYPE);
	EXPECT_EQ(texture_material_slot_lookup("$Glow:"), -1);
	EXPECT_EQ(texture_material_slot_lookup(""), -1);
}

TEST(ModelMaterialSlotTest, new_change_replaces_old_change)
{
	texture_material_change change;
	change.texture = "hull";
	change.kind = texture_material_change::Kind::Color;
	SCP_vector<texture_material_change> changes;
	texture_material_add_change(changes, change);

	// a sexp that repeats must not make the list longer
	change.value.alpha = 0.5f;
	texture_material_add_change(changes, change);
	ASSERT_EQ(changes.size(), 1u);
	EXPECT_FLOAT_EQ(changes[0].value.alpha, 0.5f);

	change.slot = TM_GLOW_TYPE;
	texture_material_add_change(changes, change);
	change.num_replacements = 1;
	texture_material_add_change(changes, change);
	EXPECT_EQ(changes.size(), 3u);
}

TEST_F(ModelMaterialTest, material_without_slot_keeps_texture)
{
	// panel.mat is empty, so the image files define the material
	EXPECT_EQ(texture_material_find_real("panel"), nullptr);
	auto def = texture_material_find("panel");
	ASSERT_NE(def, nullptr);
	EXPECT_EQ(def->maps[TM_BASE_TYPE].file, "panel");
	EXPECT_EQ(def->maps[TM_GLOW_TYPE].file, "panel-glow");
	EXPECT_TRUE(def->maps[TM_NORMAL_TYPE].empty());

	// a map file has no material of its own, and a file that a .mat file names has none
	EXPECT_EQ(texture_material_find("panel-glow"), nullptr);
	EXPECT_EQ(texture_material_find("painted-diffuse"), nullptr);
	// a .mat file is not an image
	EXPECT_EQ(texture_material_find("glass-glow"), nullptr);
	EXPECT_FALSE(texture_material_find("glass")->pseudo);
}

TEST_F(ModelMaterialTest, preload_loads_images_of_material)
{
	auto def = texture_material_find_real("painted");
	ASSERT_NE(def, nullptr);
	auto handles = texture_material_load_files(*def);
	ASSERT_EQ(handles.size(), 1u);

	// the application uses the bitmap that is already in memory
	{
		model_texture_replace replace;
		texture_material_apply_replacement(replace, 0, TM_BASE_TYPE, "painted", -1);
		EXPECT_EQ(replace[TM_BASE_TYPE], handles[0]);
	}
	// the replacement releases its reference at the end of the frame
	bm_flush_deferred_releases();
	EXPECT_TRUE(bm_is_valid(handles[0]));
	EXPECT_TRUE(bm_release_ref(handles[0]));
}

TEST_F(ModelMaterialTest, new_bitmap_does_not_get_old_color)
{
	const int handle = model_create_color_bitmap(vmd_x_vector, 0.2f);
	ASSERT_TRUE(model_is_transparent_color(handle));

	// a script frees the last reference, and then a different bitmap gets the handle
	ASSERT_TRUE(bm_release_ref(handle));
	EXPECT_FALSE(model_get_bitmap_color(handle));
	ubyte pixels[16] = {};
	ASSERT_EQ(bm_create(32, 2, 2, pixels), handle);
	EXPECT_FALSE(model_get_bitmap_color(handle));
	EXPECT_FALSE(model_is_transparent_color(handle));
	bm_release_ref(handle);
}

TEST_F(ModelMaterialTest, lock_keeps_the_color)
{
	const int handle = model_create_color_bitmap(vmd_x_vector, 0.2f);
	ASSERT_TRUE(model_is_transparent_color(handle));

	// the renderer locks the bitmap to upload it, and the lock changes the signature of the bitmap
	ASSERT_NE(bm_lock(handle, 32, BMP_TEX_XPARENT), nullptr);
	bm_unlock(handle);

	EXPECT_TRUE(model_is_transparent_color(handle));
	model_release_color_bitmap(handle);
}

TEST_F(ModelMaterialTest, curve_changes_the_slot)
{
	auto def = texture_material_find_real("curved");
	ASSERT_NE(def, nullptr);

	// the last keyframe of this curve is at x = 2, and the duration covers the full curve
	auto ramp = def->maps[TM_BASE_TYPE].scalar;
	ASSERT_TRUE(ramp.IsCurve());
	EXPECT_TRUE(ramp.IsActive());
	EXPECT_TRUE(ramp.pattern.empty());
	EXPECT_FLOAT_EQ(ramp.Evaluate(0), 0.0f);
	EXPECT_FLOAT_EQ(ramp.Evaluate(1000), 0.25f);
	EXPECT_FLOAT_EQ(ramp.Evaluate(3000), 0.75f);
	EXPECT_FLOAT_EQ(ramp.Evaluate(5000), 0.25f);

	ramp.loop = false;
	EXPECT_FLOAT_EQ(ramp.Evaluate(5000), 1.0f);

	// this curve waits for a trigger, and the options after it still apply
	const auto& glow = def->maps[TM_GLOW_TYPE];
	EXPECT_FLOAT_EQ(glow.scalar.duration, 1.0f);
	EXPECT_FLOAT_EQ(glow.scalar.Evaluate(500), 0.0f);
	EXPECT_FLOAT_EQ(glow.scalar.Evaluate(500, true), 0.25f);
	EXPECT_FLOAT_EQ(glow.scalar.Evaluate(9000, true), 1.0f);
	EXPECT_FLOAT_EQ(glow.glow.intensity, 2.0f);

	// a replacement gets the curve too
	model_texture_replace replace;
	texture_material_apply_replacement(replace, 0, TM_BASE_TYPE, "curved", -1);
	EXPECT_EQ(replace.scalars[TM_BASE_TYPE].curve, curve_get_by_name("MatRamp"));
}

TEST_F(ModelMaterialTest, curve_value_is_not_negative)
{
	texture_scalar scalar;
	scalar.curve = curve_get_by_name("MatNegative");
	scalar.loop = false;
	ASSERT_TRUE(scalar.IsCurve());
	EXPECT_FLOAT_EQ(scalar.Evaluate(500), 0.0f);

	// a curve can be brighter than the letter 'z'
	EXPECT_FLOAT_EQ(scalar.Evaluate(1000), 3.0f);
}

TEST_F(ModelMaterialTest, change_cannot_have_pattern_and_curve)
{
	SCP_string error;
	texture_material_change change;
	change.kind = texture_material_change::Kind::Scalar;
	change.value.scalar.curve = curve_get_by_name("MatRamp");
	EXPECT_TRUE(texture_material_change_is_valid(change, error)) << error;

	change.value.scalar.pattern = "az";
	EXPECT_FALSE(texture_material_change_is_valid(change, error));

	change.value.scalar.pattern.clear();
	change.value.scalar.duration = 0.0f;
	EXPECT_FALSE(texture_material_change_is_valid(change, error));

	change.value.scalar.duration = 1.0f;
	change.value.scalar.curve = static_cast<int>(Curves.size());
	EXPECT_FALSE(texture_material_change_is_valid(change, error));
}

TEST_F(ModelMaterialTest, curve_snippet)
{
	auto def = texture_material_find_real("curved");
	ASSERT_NE(def, nullptr);
	const auto& glow = def->maps[TM_GLOW_TYPE].scalar;
	EXPECT_EQ(scalar_curve::to_snippet(glow), "+Curve: EaseInQuad\n+Duration: 1\n+Loop: no\n+Autostart: no");

	texture_scalar read;
	read.pattern = "abc";
	SCP_string error;
	ASSERT_TRUE(scalar_curve::from_snippet(scalar_curve::to_snippet(glow).c_str(), read, error)) << error;
	EXPECT_EQ(read.curve, glow.curve);
	EXPECT_TRUE(read.pattern.empty());
	EXPECT_FALSE(read.loop);
	EXPECT_FALSE(read.autostart);

	// a text that is not valid does not change the scalar
	EXPECT_FALSE(scalar_curve::from_snippet("+Curve: MatRamp\n+Scalar: abc", read, error));
	EXPECT_FALSE(scalar_curve::from_snippet("+Curve: NoSuchCurve", read, error));
	EXPECT_FALSE(scalar_curve::from_snippet("+Curve: MatRamp\n+Duration: 0", read, error));
	EXPECT_EQ(read.curve, glow.curve);

	// a pattern alone replaces the curve
	ASSERT_TRUE(scalar_curve::from_snippet("abc", read, error)) << error;
	EXPECT_FALSE(read.IsCurve());
	EXPECT_EQ(read.pattern, "abc");
}

TEST_F(ModelMaterialPatternAndCurveTest, pattern_and_curve_give_a_warning)
{
	DEBUG_TEST();

	EXPECT_THROW(texture_material_init(), os::dialogs::WarningException);
}

TEST_F(ModelMaterialPatternAndCurveTest, slot_with_pattern_and_curve_uses_neither)
{
	initMaterialsWithWarnings();

	// the slots have the two keywords in a different order
	auto def = texture_material_find_real("bad");
	ASSERT_NE(def, nullptr);
	for (int type : { TM_BASE_TYPE, TM_GLOW_TYPE }) {
		EXPECT_TRUE(def->maps[type].has_color);
		EXPECT_FALSE(def->maps[type].scalar.IsActive());
	}
	EXPECT_FLOAT_EQ(def->maps[TM_GLOW_TYPE].glow.intensity, 2.0f);
	EXPECT_TRUE(def->maps[TM_SPEC_GLOSS_TYPE].scalar.IsCurve());
}

TEST_F(ModelMaterialUnknownCurveTest, invalid_curve_is_ignored)
{
	initMaterialsWithWarnings();

	auto def = texture_material_find_real("bad");
	ASSERT_NE(def, nullptr);
	for (int type : { TM_BASE_TYPE, TM_GLOW_TYPE }) {
		EXPECT_TRUE(def->maps[type].has_color);
		EXPECT_FALSE(def->maps[type].scalar.IsActive());
	}
}
