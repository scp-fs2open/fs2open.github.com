#include <gtest/gtest.h>

#include <ai/ai_profiles.h>
#include <gamesnd/eventmusic.h>
#include <graphics/lens_flare.h>
#include <localization/fhash.h>
#include <lighting/lighting_profiles.h>
#include <mission/missionparse.h>
#include <missioneditor/common.h>
#include <missioneditor/missionsave.h>
#include <object/object.h>
#include <ship/ship.h>
#include <util/FSTestFixture.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>

// The mission save and the mission parse of the camera lens are two separate functions. These tests
// save a mission, read the file again, and compare.
class CameraLensSaveTest : public test::FSTestFixture {
  public:
	CameraLensSaveTest() : test::FSTestFixture(INIT_CFILE) {}

	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		graphics::lens_flare_init();
		saved_used_list = {obj_used_list.next, obj_used_list.prev};
		saved_ship_list = {Ship_obj_list.next, Ship_obj_list.prev};
		list_init(&obj_used_list);
		list_init(&Ship_obj_list);
		lighting_profiles::load_profiles();
		ai_profiles_init();
		saved_soundtrack = Current_soundtrack_num;
		std::copy(std::begin(Mission_music), std::end(Mission_music), std::begin(saved_music));
		Current_soundtrack_num = -1;
		std::fill(std::begin(Mission_music), std::end(Mission_music), -1);
		fhash_init(); // the save writes XSTR tags
		fhash_activate();

		const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
		file = ::testing::TempDir() + "fso_" + info->name() + "_" + std::to_string(std::random_device{}()) + ".fs2";

		The_mission.Reset();
		The_mission.name = "Lens test";
		The_mission.author = "Test";
	}

	void TearDown() override
	{
		std::remove(file.c_str());
		Current_soundtrack_num = saved_soundtrack;
		std::copy(std::begin(saved_music), std::end(saved_music), std::begin(Mission_music));
		The_mission.Reset();
		fhash_flush();
		fhash_deactivate();
		graphics::lens_flare_close();
		// The object lookups use a null head to find out that no object list exists. A head that stays
		// initialized makes them read the other lists, which are still null, and that stops a later test.
		std::tie(obj_used_list.next, obj_used_list.prev) = saved_used_list;
		std::tie(Ship_obj_list.next, Ship_obj_list.prev) = saved_ship_list;
		test::FSTestFixture::TearDown();
	}

	// Save The_mission, and read the mission info section back into The_mission.
	void round_trip() const
	{
		Fred_mission_save save;
		ASSERT_EQ(save.save_autosave_file(file.c_str()), 0);
		The_mission.camera_lens_name = "not read";
		ASSERT_EQ(get_mission_info(file.c_str(), &The_mission, false, true), 0);
	}

	std::string text() const
	{
		std::ifstream in(file);
		std::stringstream buf;
		buf << in.rdbuf();
		return buf.str();
	}

	std::string file;
	std::pair<object*, object*> saved_used_list;
	std::pair<ship_obj*, ship_obj*> saved_ship_list;
	int saved_soundtrack = -1;
	int saved_music[NUM_SCORES] = {};
};

TEST_F(CameraLensSaveTest, EveryFieldSurvivesTheRoundTrip)
{
	graphics::lens_overrides expected;
	graphics::lens_aperture& ap = expected.aperture.emplace();
	ap.blades = 9;
	// All values are different, and in the range of each field. They have three decimals, because the file has six.
	int thousandths = 125;
	const auto next_value = [&thousandths] { return i2fl(thousandths += 5) / 1000.0f; };
	for (const auto& field : Lens_aperture_mission_fields) {
		field.ref(ap) = next_value();
	}
	graphics::lens_anamorphic& an = expected.anamorphic.emplace();
	for (const auto& field : Lens_anamorphic_mission_fields) {
		field.ref(an) = next_value();
	}
	an.streak.tint[0] = 0.25f;
	an.streak.tint[1] = 0.5f;
	an.streak.tint[2] = 0.75f;
	expected.intensity = 0.375f;
	expected.ghost_brightness = 12.5f;
	expected.starburst_brightness = 2.5f;
	expected.starburst = false;
	expected.starburst_scale = 1.5f;
	expected.keep_sun_bitmap = true;
	expected.max_ghosts = graphics::lens_settings().max_ghosts; // an override with the default value stays an override

	The_mission.camera_lens_name = "tessar_50mm";
	The_mission.camera_lens_overrides = expected;
	ASSERT_NO_FATAL_FAILURE(round_trip());
	EXPECT_EQ(The_mission.camera_lens_name, "tessar_50mm");
	EXPECT_TRUE(The_mission.camera_lens_overrides == expected);

	// The second save goes over the text of the first one
	ASSERT_NO_FATAL_FAILURE(round_trip());
	EXPECT_EQ(The_mission.camera_lens_name, "tessar_50mm");
	EXPECT_TRUE(The_mission.camera_lens_overrides == expected);
}

// NO is not the same as no value, because the lens can have YES in its table.
TEST_F(CameraLensSaveTest, KeepSunBitmapAloneSurvivesTheRoundTrip)
{
	for (const bool keep : {true, false}) {
		SCOPED_TRACE(keep);
		The_mission.camera_lens_overrides.clear();
		The_mission.camera_lens_overrides.keep_sun_bitmap = keep;
		EXPECT_TRUE(check_for_26_3_data());
		ASSERT_NO_FATAL_FAILURE(round_trip());
		ASSERT_TRUE(The_mission.camera_lens_overrides.keep_sun_bitmap.has_value());
		EXPECT_EQ(*The_mission.camera_lens_overrides.keep_sun_bitmap, keep);
	}
}

// <none> must stay different from a mission that names no lens, and a name that no table defines
// must not get lost in the editor.
TEST_F(CameraLensSaveTest, TheLensNameIsKeptAsWritten)
{
	for (const char* name : {"<none>", "lens_of_another_mod"}) {
		SCOPED_TRACE(name);
		The_mission.camera_lens_name = name;
		ASSERT_NO_FATAL_FAILURE(round_trip());
		EXPECT_EQ(The_mission.camera_lens_name, name);
		EXPECT_FALSE(The_mission.camera_lens_overrides.any());
	}
}

TEST_F(CameraLensSaveTest, AMissionWithoutALensWritesNothing)
{
	ASSERT_NO_FATAL_FAILURE(round_trip());
	EXPECT_TRUE(The_mission.camera_lens_name.empty());
	EXPECT_EQ(text().find("Lens"), text().find("Lens test")) << "a lens option is in the file";

	// The same after the designer removes the lens of a mission
	The_mission.camera_lens_name = "tessar_50mm";
	ASSERT_NO_FATAL_FAILURE(round_trip());
	The_mission.camera_lens_name.clear();
	ASSERT_NO_FATAL_FAILURE(round_trip());
	EXPECT_TRUE(The_mission.camera_lens_name.empty());
	EXPECT_EQ(text().find("$Camera Lens:"), std::string::npos);
}

// The editors write the token of the selected entry, so the selection must find the lens of the mission.
TEST_F(CameraLensSaveTest, TheEditorListFindsTheLensOfTheMission)
{
	int selected = -1;
	EXPECT_EQ(get_camera_lens_options("", &selected).at(selected).token, "");
	EXPECT_EQ(get_camera_lens_options("<Default>", &selected).at(selected).token, "");
	EXPECT_EQ(get_camera_lens_options("<None>", &selected).at(selected).token, "<none>");
	EXPECT_EQ(get_camera_lens_options("Tessar_50MM", &selected).at(selected).token, "tessar_50mm");

	const size_t known = get_camera_lens_options("", &selected).size();
	const auto options = get_camera_lens_options("lens_of_another_mod", &selected);
	EXPECT_EQ(options.size(), known + 1);
	EXPECT_EQ(options.at(selected).token, "lens_of_another_mod");
}
