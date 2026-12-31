#include <gtest/gtest.h>

#include "lighting/lighting_profiles.h"
#include "missioneditor/backgroundimport.h"
#include "nebula/neb.h"
#include "parse/parselo.h"

#include "util/FSTestFixture.h"

#include <cstdio>
#include <fstream>

class BackgroundImportTest : public test::FSTestFixture {
 public:
	BackgroundImportTest() : test::FSTestFixture(INIT_CFILE) {}

 protected:
	void SetUp() override {
		test::FSTestFixture::SetUp();
		lighting_profiles::load_profiles();
		stop_parse();

		_saved_poofs = Poof_info;
		Poof_info.clear();
		for (const char* name : {"PoofA", "PoofB", "PoofC"}) {
			poof_info info;
			strcpy_s(info.name, name);
			Poof_info.push_back(info);
		}
	}

	void TearDown() override {
		Poof_info = _saved_poofs;
		std::remove(_path.c_str());
		test::FSTestFixture::TearDown();
	}

	bool read(const std::string& contents) {
		_path = testing::TempDir() + "background_import_test.fs2";
		std::ofstream(_path, std::ios::binary) << contents;
		return read_mission_background_settings(_path.c_str(), settings, &error);
	}

	static std::string mission(const std::string& info, const std::string& background) {
		return "#Mission Info\n\n$Version: 0.10\n$Name: Test\n$Author: Someone\n$Created: 04/15/99 at 10:36:45\n"
			   "$Modified: 05/01/99 at 11:00:00\n$Notes:\n+Storm: a line in the notes\n# not a section\n$End Notes:\n\n"
			   "$Mission Desc:\n+NebAwacs: 1.0\n$end_multi_text\n\n+Game Type Flags: 1\n" + info +
			   "\n#Plot Info\n\n$Tour: Blah\n\n#Background bitmaps\t\t;! 0 total\n\n" + background +
			   "\n#Asteroid Fields\n\n#End\n";
	}

	static std::string flags(std::initializer_list<Mission::Mission_Flags> list) {
		flagset<Mission::Mission_Flags> f;
		for (auto flag : list) {
			f.set(flag);
		}
		return "+Flags: " + std::to_string(f.to_u64()) + "\n";
	}

	mission_background_settings settings;
	SCP_string error;
	std::string _path;
	SCP_vector<poof_info> _saved_poofs;
};

static const std::string Empty_background = "$Num stars: 500\n$Ambient light level: 0\n";
static const std::string Two_backgrounds =
	"\n$Bitmap List:\n+Flags: ( \"corrected angles\" )\n$Sun: SunA\n+Angles: 0.1 0.0 0.2\n+Scale: 1.0\n"
	"\n$Bitmap List:\n+Flags: ( \"corrected angles\" )\n$Sun: SunB\n+Angles: 0.1 0.0 0.2\n+Scale: 2.0\n"
	"$Starbitmap: Planet\n+Angles: 0.1 0.2 0.3\n+ScaleX: 1.0\n+ScaleY: 2.0\n+DivX: 1\n+DivY: 1\n"
	"\n$Environment Map: envmap\n";

TEST_F(BackgroundImportTest, reads_general_and_skybox_settings) {
	ASSERT_TRUE(read(mission(flags({Mission::Mission_Flags::Subspace}) +
		"$Skybox Model: sky.pof\n+Skybox Orientation:\n\t0.0, 0.0, 1.0,\n\t0.0, 1.0, 0.0,\n\t-1.0, 0.0, 0.0\n"
		"+Skybox Flags: 12\n$AI Profile: FS2 RETAIL\n$Lighting Profile: Bright\n",
		"$Num stars: 1234\n$Ambient light level: 3947580\n" + Two_backgrounds))) << error;
	EXPECT_EQ(settings.num_stars, 1234);
	EXPECT_EQ(settings.ambient_light_level, 3947580);
	EXPECT_EQ(settings.lighting_profile_name, "Bright");
	EXPECT_EQ(settings.skybox_model, "sky.pof");
	EXPECT_EQ(settings.skybox_flags, 12);
	EXPECT_FLOAT_EQ(settings.skybox_orientation.vec.rvec.xyz.z, 1.0f);
	EXPECT_TRUE(settings.subspace);
	EXPECT_FALSE(settings.fullneb);
	EXPECT_EQ(settings.envmap_name, "envmap");

	ASSERT_EQ(settings.backgrounds.size(), 2u);
	EXPECT_STREQ(settings.backgrounds[0].suns.at(0).filename, "SunA");
	EXPECT_STREQ(settings.backgrounds[1].suns.at(0).filename, "SunB");
	EXPECT_STREQ(settings.backgrounds[1].bitmaps.at(0).filename, "Planet");
}

TEST_F(BackgroundImportTest, missing_settings_get_defaults) {
	settings.skybox_model = "old.pof";
	settings.envmap_name = "old";
	settings.nebula_index = 2;
	ASSERT_TRUE(read(mission("", Empty_background))) << error;
	EXPECT_EQ(settings.ambient_light_level, DEFAULT_AMBIENT_LIGHT_LEVEL);
	EXPECT_EQ(settings.lighting_profile_name, lighting_profiles::default_name());
	EXPECT_EQ(settings.skybox_model, "");
	EXPECT_EQ(settings.skybox_flags, DEFAULT_NMODEL_FLAGS);
	EXPECT_EQ(settings.envmap_name, "");
	EXPECT_EQ(settings.nebula_index, -1);
	// the text blocks contain lines that look like these settings
	EXPECT_EQ(settings.storm_name, "none");
	EXPECT_FLOAT_EQ(settings.neb2_awacs, -1.0f);
	EXPECT_EQ(settings.poofs, SCP_vector<bool>({true, true, true}));
	ASSERT_EQ(settings.backgrounds.size(), 1u);
	EXPECT_TRUE(stars_background_empty(settings.backgrounds[0]));
}

TEST_F(BackgroundImportTest, reads_full_nebula) {
	ASSERT_TRUE(read(mission(flags({Mission::Mission_Flags::Fullneb, Mission::Mission_Flags::Toggle_ship_trails,
			Mission::Mission_Flags::Fullneb_background_bitmaps}) +
		"+NebAwacs: 2500.0\n+Storm: s_standard\n+Fog 1000m Visibility: 0.5\n+Fog Near Distance: 20.0\n"
		"+Fog Skybox Clip Distance: 3000.0\n+Fog Clip Distance: 4000.0\n",
		Empty_background + "+Neb2: nbackblue1\n+Neb2Color: ( 1 2 3 )\n+Neb2 Poofs List: ( \"PoofB\" )\n" + Two_backgrounds))) << error;
	EXPECT_TRUE(settings.fullneb);
	EXPECT_TRUE(settings.toggle_ship_trails);
	EXPECT_TRUE(settings.fullneb_background_bitmaps);
	EXPECT_FLOAT_EQ(settings.neb2_awacs, 2500.0f);
	EXPECT_EQ(settings.storm_name, "s_standard");
	EXPECT_EQ(settings.neb2_texture_name, "nbackblue1");
	EXPECT_TRUE(settings.fog_color_override);
	EXPECT_EQ(settings.fog_color[2], 3);
	EXPECT_EQ(settings.poofs, SCP_vector<bool>({false, true, false}));
	EXPECT_FALSE(settings.fog_save_legacy_values);
	EXPECT_FLOAT_EQ(settings.fog_1000m_visibility, 0.5f);
	EXPECT_FLOAT_EQ(settings.fog_near_distance, 20.0f);
	EXPECT_FLOAT_EQ(settings.fog_skybox_clip_distance, 3000.0f);
	EXPECT_FLOAT_EQ(settings.fog_clip_distance, 4000.0f);
	EXPECT_EQ(settings.backgrounds.size(), 2u);
}

TEST_F(BackgroundImportTest, converts_legacy_fog_and_poof_flags) {
	ASSERT_TRUE(read(mission(flags({Mission::Mission_Flags::Fullneb}) + "+Fog Near Mult: 2.0\n+Fog Far Mult: 1.0\n",
		Empty_background + "+Neb2: nbackblue1\n+Neb2Flags: 5\n"))) << error;
	EXPECT_TRUE(settings.fog_save_legacy_values);
	EXPECT_FLOAT_EQ(settings.fog_legacy_near_mult, 2.0f);
	EXPECT_FLOAT_EQ(settings.fog_near_distance, 20.0f);
	EXPECT_FLOAT_EQ(settings.fog_1000m_visibility, powf(10.0f, -100.0f / 73.0f));
	EXPECT_EQ(settings.poofs, SCP_vector<bool>({true, false, true}));
}

// The nebula is between the ambient light and the suns, and a retail mission has no "$Bitmap List:"
TEST_F(BackgroundImportTest, reads_retail_background_after_old_nebula) {
	ASSERT_TRUE(read(mission("", Empty_background + "+Nebula: Nebula02\n+Color: Green\n+Pitch: 10\n+Bank: 20\n+Heading: 30\n"
		"$Sun: SunA\n+Angles: 0.1 0.0 0.2\n+Scale: 1.0\n"))) << error;
	EXPECT_EQ(settings.nebula_index, 1);
	EXPECT_STREQ(Nebula_colors[settings.nebula_palette], "Green");
	EXPECT_EQ(settings.nebula_pitch, 10);
	EXPECT_EQ(settings.nebula_bank, 20);
	EXPECT_EQ(settings.nebula_heading, 30);
	ASSERT_EQ(settings.backgrounds.size(), 1u);
	EXPECT_EQ(settings.backgrounds[0].suns.size(), 1u);
}

TEST_F(BackgroundImportTest, refuses_damaged_files) {
	settings.num_stars = 42;
	const auto good = mission("", Empty_background);
	EXPECT_FALSE(read(""));
	EXPECT_FALSE(read(good.substr(0, good.find("#Background bitmaps"))));
	EXPECT_FALSE(read(good.substr(0, good.find("$Ambient light level:"))));
	EXPECT_FALSE(error.empty());
	EXPECT_EQ(settings.num_stars, 42);
}

// Saving takes the open mission's comments from Parse_text_raw
TEST_F(BackgroundImportTest, leaves_the_open_missions_text_alone) {
	ASSERT_TRUE(read("; a comment of the open mission\n" + mission("", Empty_background)));
	read_file_text(_path.c_str());
	reset_parse();
	const SCP_string open_mission = Parse_text_raw;
	const char* position = Mp;

	ASSERT_TRUE(read(mission("", Empty_background)));
	EXPECT_EQ(open_mission, Parse_text_raw);
	EXPECT_EQ(position, Mp);
	stop_parse();
}

TEST_F(BackgroundImportTest, apply_replaces_the_open_missions_settings) {
	ASSERT_TRUE(read(mission(flags({Mission::Mission_Flags::Subspace}),
		"$Num stars: 77\n$Ambient light level: 3947580\n" + Two_backgrounds))) << error;

	const int saved_fred_running = Fred_running;
	Fred_running = 1;	// the suns do not exist in the test data, which is a warning in the game
	The_mission.Reset();
	The_mission.flags.set(Mission::Mission_Flags::Fullneb);
	The_mission.flags.set(Mission::Mission_Flags::Red_alert);
	strcpy_s(The_mission.skybox_model, "old.pof");
	Backgrounds.clear();
	Backgrounds.resize(2);

	apply_mission_background_settings(settings, 1, 0);

	EXPECT_EQ(Num_stars, 77);
	EXPECT_EQ(The_mission.ambient_light_level, 3947580);
	EXPECT_STREQ(The_mission.skybox_model, "");
	EXPECT_STREQ(The_mission.envmap_name, "envmap");
	EXPECT_TRUE(The_mission.flags[Mission::Mission_Flags::Subspace]);
	EXPECT_FALSE(The_mission.flags[Mission::Mission_Flags::Fullneb]);
	EXPECT_TRUE(The_mission.flags[Mission::Mission_Flags::Red_alert]);
	EXPECT_STREQ(Backgrounds[0].suns.at(0).filename, "SunB");
	EXPECT_TRUE(stars_background_empty(Backgrounds[1]));

	Backgrounds.clear();
	The_mission.Reset();
	Fred_running = saved_fred_running;
}
