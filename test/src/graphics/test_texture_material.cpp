#include <gtest/gtest.h>
#include <bmpman/bmpman.h>
#include <cfile/cfile.h>
#include <globalincs/systemvars.h>
#include <graphics/texture_material.h>
#include <lighting/lighting_profiles.h>
#include <osapi/dialogs.h>
#include <parse/parselo.h>

#include "util/FSTestFixture.h"

namespace {

// looks the name up as if for a texture in this folder's mod
const texture_material* find_material(const char* name, int dir_type)
{
	return texture_material_find(name, dir_type, cf_find_file_location("mat_plain.png", CF_TYPE_MAPS));
}

// Debug test builds turn Warning() into an exception, Release builds only count it
void expect_warning(const char* name, int dir_type, const char* text)
{
#ifndef NDEBUG
	try {
		find_material(name, dir_type);
		FAIL() << "expected a warning containing '" << text << "'";
	} catch (const os::dialogs::WarningException& e) {
		EXPECT_NE(SCP_string(e.what()).find(text), SCP_string::npos) << e.what();
	}
#else
	int warnings = Global_warning_count;
	find_material(name, dir_type);
	EXPECT_EQ(Global_warning_count, warnings + 1) << "expected a warning containing '" << text << "'";
#endif
}

} // namespace

class TextureMaterialTest : public test::FSTestFixture {
public:
	TextureMaterialTest() : test::FSTestFixture(INIT_CFILE) {
		pushModDir("graphics");
		pushModDir("texture_material");
	}

protected:
	void TearDown() override {
		texture_material_reset();
		test::FSTestFixture::TearDown();
	}
};

class TextureMaterialBitmapTest : public test::FSTestFixture {
public:
	TextureMaterialBitmapTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS) {
		pushModDir("graphics");
		pushModDir("texture_material");
	}

protected:
	// the fixture runs as a standalone server, where bmpman swaps every name for a placeholder
	void SetUp() override {
		test::FSTestFixture::SetUp();
		_was_standalone = Is_standalone;
		Is_standalone = 0;
	}

	void TearDown() override {
		Is_standalone = _was_standalone;
		test::FSTestFixture::TearDown();
		texture_material_reset();
	}

private:
	int _was_standalone = 0;
};

TEST_F(TextureMaterialTest, reads_both_glow_values) {
	auto mat = find_material("mat_glow", CF_TYPE_MAPS);
	ASSERT_NE(mat, nullptr);
	EXPECT_FLOAT_EQ(*mat->glow.intensity, 2.5f);
	EXPECT_FLOAT_EQ(*mat->glow.hdr_multiplier, 6.0f);
}

TEST_F(TextureMaterialTest, unset_values_stay_unset) {
	auto mat = find_material("mat_intensity_only", CF_TYPE_MAPS);
	ASSERT_NE(mat, nullptr);
	EXPECT_FLOAT_EQ(*mat->glow.intensity, 0.75f);
	EXPECT_FALSE(mat->glow.hdr_multiplier.has_value());
}

TEST_F(TextureMaterialTest, text_that_grows_when_processed_fits) {
	expect_warning("mat_sharp_s_body", CF_TYPE_MAPS, "Unhandled line");
#ifdef NDEBUG
	EXPECT_FLOAT_EQ(*find_material("mat_sharp_s_body", CF_TYPE_MAPS)->glow.intensity, 2.0f);
#endif
}

TEST_F(TextureMaterialTest, texture_without_a_mat_file) {
	EXPECT_EQ(find_material("mat_plain", CF_TYPE_MAPS), nullptr);
}

TEST_F(TextureMaterialTest, extension_and_case_are_ignored) {
	auto upper = find_material("MAT_GLOW.png", CF_TYPE_MAPS);
	ASSERT_NE(upper, nullptr);
	EXPECT_EQ(find_material("mat_glow", CF_TYPE_MAPS), upper);
	EXPECT_EQ(find_material("mat_glow.dds", CF_TYPE_MAPS), upper);
}

TEST_F(TextureMaterialTest, directory_type_is_part_of_the_lookup) {
	auto any = find_material("mat_fx", CF_TYPE_ANY);
	ASSERT_NE(any, nullptr);
	EXPECT_FLOAT_EQ(*any->glow.intensity, 6.0f);
	EXPECT_EQ(find_material("mat_fx", CF_TYPE_MAPS), nullptr);
	EXPECT_NE(find_material("mat_fx", CF_TYPE_EFFECTS), nullptr);
}

TEST_F(TextureMaterialTest, an_empty_file_sets_nothing) {
	const int warnings = Global_warning_count;
	auto mat = find_material("mat_empty", CF_TYPE_MAPS);
	ASSERT_NE(mat, nullptr);
	EXPECT_FALSE(mat->glow.intensity.has_value());
	EXPECT_FALSE(mat->glow.hdr_multiplier.has_value());
	EXPECT_EQ(Global_warning_count, warnings);
}

TEST_F(TextureMaterialTest, a_missing_value_is_ignored) {
	expect_warning("mat_no_value", CF_TYPE_MAPS, "needs a number");
#ifdef NDEBUG
	auto mat = find_material("mat_no_value", CF_TYPE_MAPS);
	EXPECT_FALSE(mat->glow.intensity.has_value());
	EXPECT_FLOAT_EQ(*mat->glow.hdr_multiplier, 4.0f);
#endif
}

TEST_F(TextureMaterialTest, an_out_of_range_value_is_clamped) {
	expect_warning("mat_huge", CF_TYPE_MAPS, "above");
#ifdef NDEBUG
	EXPECT_FLOAT_EQ(*find_material("mat_huge", CF_TYPE_MAPS)->glow.intensity, lighting_profiles::MAX_GLOW_MAP_VALUE);
#endif
}

TEST_F(TextureMaterialTest, extra_text_and_unknown_entries_warn_and_keep_the_rest) {
	expect_warning("mat_trailing", CF_TYPE_MAPS, "extra text");
	expect_warning("mat_unknown_key", CF_TYPE_MAPS, "Unhandled line");
#ifdef NDEBUG
	EXPECT_FLOAT_EQ(*find_material("mat_trailing", CF_TYPE_MAPS)->glow.intensity, 2.0f);
	EXPECT_FLOAT_EQ(*find_material("mat_unknown_key", CF_TYPE_MAPS)->glow.intensity, 1.25f);
#endif
}

TEST_F(TextureMaterialTest, an_outer_parse_resumes_after_a_mat_file) {
#ifndef NDEBUG
	EXPECT_THROW(find_material("mat_no_value", CF_TYPE_MAPS), os::dialogs::WarningException);
	// a parse left paused makes this read fail
	EXPECT_NO_THROW(read_file_text("mat_glow.mat", CF_TYPE_MAPS));
#endif
	char outer[] = "$Outer: 1\n";
	PauseParseGuard outer_guard(outer, "outer");
	const texture_material* mat = find_material("mat_intensity_only", CF_TYPE_MAPS);
	EXPECT_NE(mat, nullptr);
	EXPECT_EQ(Mp, outer);
}

TEST_F(TextureMaterialBitmapTest, loaded_texture_carries_its_material) {
	int textured = bm_load("mat_textured", CF_TYPE_MAPS);
	ASSERT_GE(textured, 0);
	auto mat = bm_get_texture_material(textured);
	ASSERT_NE(mat, nullptr);
	EXPECT_FLOAT_EQ(*mat->glow.intensity, 4.0f);

	int plain = bm_load("mat_plain", CF_TYPE_MAPS);
	ASSERT_GE(plain, 0);
	EXPECT_EQ(bm_get_texture_material(plain), nullptr);

	EXPECT_EQ(bm_get_texture_material(-1), nullptr);
}

TEST_F(TextureMaterialBitmapTest, eff_frames_share_the_material) {
	int nframes = 0;
	int first = bm_load_animation("mat_anim", &nframes, nullptr, nullptr, nullptr, false, CF_TYPE_MAPS);
	ASSERT_GE(first, 0);
	ASSERT_EQ(nframes, 2);

	for (int i = 0; i < nframes; i++) {
		auto mat = bm_get_texture_material(first + i);
		ASSERT_NE(mat, nullptr);
		EXPECT_FLOAT_EQ(*mat->glow.hdr_multiplier, 8.0f);
	}
}

TEST_F(TextureMaterialBitmapTest, apng_frames_share_the_material) {
	int nframes = 0;
	int first = bm_load_animation("mat_apng", &nframes, nullptr, nullptr, nullptr, false, CF_TYPE_MAPS);
	ASSERT_GE(first, 0);
	ASSERT_EQ(nframes, 2);

	for (int i = 0; i < nframes; i++) {
		auto mat = bm_get_texture_material(first + i);
		ASSERT_NE(mat, nullptr);
		EXPECT_FLOAT_EQ(*mat->glow.intensity, 9.0f);
	}
}

// this test's own folder is a second mod with a lower priority; it has other_mod.png, other_mod.mat and mat_plain.mat, and the
// first mod has an other_mod.mat of its own
TEST_F(TextureMaterialBitmapTest, only_a_mat_from_the_same_mod_is_used) {
	const int higher = bm_load("mat_plain", CF_TYPE_MAPS);
	ASSERT_GE(higher, 0);
	EXPECT_EQ(bm_get_texture_material(higher), nullptr);

	const int lower = bm_load("other_mod", CF_TYPE_MAPS);
	ASSERT_GE(lower, 0);
	ASSERT_NE(bm_get_texture_material(lower), nullptr);
	EXPECT_FLOAT_EQ(*bm_get_texture_material(lower)->glow.intensity, 7.0f);
}
