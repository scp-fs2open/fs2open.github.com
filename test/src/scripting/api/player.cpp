#include "globalincs/systemvars.h"
#include "playerman/player.h"
#include "stats/medals.h"

#include "scripting/ScriptingTestFixture.h"

namespace
{

class ScriptingPlayerTest : public test::scripting::ScriptingTestFixture
{
  public:
	ScriptingPlayerTest() : test::scripting::ScriptingTestFixture(INIT_CFILE)
	{
		pushModDir("player");
	}

  protected:
	void TearDown() override
	{
		Medals.clear();
		// the scripts write to the global player
		Players[Player_num].stats.init();
		Players[Player_num].flags &= ~PLAYER_FLAGS_PROMOTED;
		Game_mode = _saved_game_mode;
		test::scripting::ScriptingTestFixture::TearDown();
	}

	int _saved_game_mode = Game_mode;
};

} // namespace

TEST_F(ScriptingPlayerTest, liveStats)
{
	this->EvalTestScript();
}

TEST_F(ScriptingPlayerTest, negativeMissionScore)
{
	this->EvalTestScript();
}

TEST_F(ScriptingPlayerTest, multiplayerGuard)
{
	// a medal for the script to try to grant
	Medals.emplace_back();
	strcpy_s(Medals.back().name, "Test Medal");

	Game_mode |= GM_MULTIPLAYER;
	this->EvalTestScript();
}
