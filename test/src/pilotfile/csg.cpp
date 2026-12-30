#include "controlconfig/controlsconfig.h"
#include "cutscene/cutscenes.h"
#include "globalincs/systemvars.h"
#include "mission/missioncampaign.h"
#include "options/OptionsManager.h"
#include "pilotfile/pilotfile.h"
#include "playerman/player.h"
#include "util/FSTestFixture.h"

#include <gtest/gtest.h>

class PilotSavefileTest : public test::FSTestFixture {
 public:
	PilotSavefileTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS | INIT_FONTS) {
		pushModDir("pilotfile");
		pushModDir("csg");
	}

 protected:
	void SetUp() override {
		test::FSTestFixture::SetUp();

		control_config_common_init();
		cutscene_init();

		Player_num = 0;
		Players[Player_num].reset();
	}

	void TearDown() override {
		for (auto callsign : { "csg_a", "csg_b" }) {
			for (auto campaign : { "csg_one", "csg_two" }) {
				delete_savefile(callsign, campaign);
			}
			cf_delete((SCP_string(callsign) + ".hdp").c_str(), CF_TYPE_DATA);
		}

		Game_mode &= ~GM_MULTIPLAYER;
		mission_campaign_clear();
		Cutscenes.clear();
		Players[Player_num].reset();

		// Loading a savefile leaves its settings as pending edits, and their listeners dereference Player
		options::OptionsManager::instance()->discardChanges();

		control_config_common_close();

		test::FSTestFixture::TearDown();
	}

	// what selecting a pilot or a campaign ends up doing
	static void load_campaign(const char* callsign, const char* campaign) {
		strcpy_s(Players[Player_num].callsign, callsign);
		ASSERT_EQ(mission_campaign_load(campaign, nullptr, &Players[Player_num]), 0);
	}

	static void delete_savefile(const char* callsign, const char* campaign) {
		auto filename = SCP_string(callsign) + "." + campaign + ".csg";
		cf_delete(filename.c_str(), CF_TYPE_PLAYERS, CF_LOCATION_ROOT_USER | CF_LOCATION_ROOT_GAME | CF_LOCATION_TYPE_ROOT);
	}

	static SCP_vector<SCP_string> viewable_cutscenes() {
		SCP_vector<SCP_string> filenames;
		for (const auto& cut : Cutscenes) {
			if (cut.flags[Cutscene::Cutscene_Flags::Viewable]) {
				filenames.emplace_back(cut.filename);
			}
		}
		return filenames;
	}

	const SCP_vector<SCP_string> only_default{ "intro.mve" };
	const SCP_vector<SCP_string> with_middle{ "intro.mve", "middle.mve" };
	const SCP_vector<SCP_string> with_ending{ "intro.mve", "ending.mve" };
};

TEST_F(PilotSavefileTest, cutscene_unlocks_do_not_leak_to_another_pilot) {
	// the other pilot already has a savefile without any unlocks
	load_campaign("csg_b", "csg_one");

	load_campaign("csg_a", "csg_one");
	cutscene_mark_viewable("middle.mve");
	ASSERT_TRUE(Pilot.save_savefile());

	load_campaign("csg_b", "csg_one");
	EXPECT_EQ(viewable_cutscenes(), only_default);
	ASSERT_TRUE(Pilot.save_savefile());

	// check what was saved for each pilot, as seen after a restart
	cutscene_init();
	load_campaign("csg_b", "csg_one");
	EXPECT_EQ(viewable_cutscenes(), only_default);
	load_campaign("csg_a", "csg_one");
	EXPECT_EQ(viewable_cutscenes(), with_middle);
}

TEST_F(PilotSavefileTest, cutscene_unlocks_do_not_leak_to_another_campaign) {
	load_campaign("csg_a", "csg_one");
	cutscene_mark_viewable("middle.mve");
	ASSERT_TRUE(Pilot.save_savefile());

	// this campaign has no savefile yet, so it gets a new one
	load_campaign("csg_a", "csg_two");
	EXPECT_EQ(viewable_cutscenes(), only_default);
	cutscene_mark_viewable("ending.mve");
	ASSERT_TRUE(Pilot.save_savefile());

	load_campaign("csg_a", "csg_one");
	EXPECT_EQ(viewable_cutscenes(), with_middle);
	load_campaign("csg_a", "csg_two");
	EXPECT_EQ(viewable_cutscenes(), with_ending);
}

// multiplayer has no savefile, but it unlocks cutscenes too
TEST_F(PilotSavefileTest, cutscene_unlocks_do_not_leak_to_or_from_multiplayer) {
	load_campaign("csg_a", "csg_one");
	cutscene_mark_viewable("middle.mve");
	ASSERT_TRUE(Pilot.save_savefile());

	Game_mode |= GM_MULTIPLAYER;
	strcpy_s(Players[Player_num].callsign, "csg_b");
	EXPECT_FALSE(Pilot.load_savefile(&Players[Player_num], "csg_one"));
	EXPECT_EQ(viewable_cutscenes(), only_default);
	cutscene_mark_viewable("ending.mve");
	EXPECT_FALSE(Pilot.load_savefile(&Players[Player_num], "csg_one"));
	EXPECT_EQ(viewable_cutscenes(), with_ending);

	Game_mode &= ~GM_MULTIPLAYER;
	load_campaign("csg_a", "csg_one");
	EXPECT_EQ(viewable_cutscenes(), with_middle);
}

// the movies at the end of a campaign play after the last save, and then the main hall loads the campaign again
TEST_F(PilotSavefileTest, cutscene_unlocked_after_the_last_save_is_kept) {
	load_campaign("csg_a", "csg_one");
	cutscene_mark_viewable("ending.mve");

	load_campaign("csg_a", "csg_one");
	EXPECT_EQ(viewable_cutscenes(), with_ending);

	load_campaign("csg_a", "csg_two");
	EXPECT_EQ(viewable_cutscenes(), only_default);
	load_campaign("csg_a", "csg_one");
	EXPECT_EQ(viewable_cutscenes(), with_ending);
}

TEST_F(PilotSavefileTest, cutscene_unlocks_are_reset_with_the_campaign) {
	load_campaign("csg_a", "csg_one");
	cutscene_mark_viewable("middle.mve");
	ASSERT_TRUE(Pilot.save_savefile());

	delete_savefile("csg_a", "csg_one");
	load_campaign("csg_a", "csg_one");
	EXPECT_EQ(viewable_cutscenes(), only_default);
}
