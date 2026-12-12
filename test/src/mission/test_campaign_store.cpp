
#include <gtest/gtest.h>

#include <algorithm>

#include "globalincs/systemvars.h"
#include "mission/missioncampaign.h"
#include "mission/missionparse.h"
#include "parse/sexp.h"

// a skip that ends the campaign leaves no current mission, but the loaded mission's variables must still be stored
TEST(CampaignStore, on_close_variables_stored_without_current_mission)
{
	const int saved_game_mode = Game_mode;

	Game_mode |= GM_CAMPAIGN_MODE;
	Campaign.missions[0].name = vm_strdup("test.fs2");
	Campaign.num_missions = 1;
	Campaign.current_mission = -1;
	strcpy_s(Mission_filename, "test.fs2");
	sexp_add_variable("5", "on_close_var", SEXP_VARIABLE_NUMBER | SEXP_VARIABLE_SAVE_ON_MISSION_CLOSE, 0);

	mission_campaign_store_variables(SEXP_VARIABLE_SAVE_ON_MISSION_CLOSE, false);

	auto it = std::find_if(Campaign.persistent_variables.begin(), Campaign.persistent_variables.end(),
		[](const sexp_variable& var) { return !stricmp(var.variable_name, "on_close_var"); });
	EXPECT_NE(it, Campaign.persistent_variables.end());
	if (it != Campaign.persistent_variables.end())
	{
		EXPECT_STREQ(it->text, "5");
	}

	Sexp_variables[0].type = SEXP_VARIABLE_NOT_USED;
	Campaign.persistent_variables.clear();
	vm_free(Campaign.missions[0].name);
	Campaign.missions[0].name = nullptr;
	Campaign.num_missions = 0;
	Mission_filename[0] = '\0';
	Game_mode = saved_game_mode;
}
