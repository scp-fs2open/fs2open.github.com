#include "playerman/player.h"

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
		// the scripts write to the global player's stats
		Players[Player_num].stats.init();
		test::scripting::ScriptingTestFixture::TearDown();
	}
};

} // namespace

TEST_F(ScriptingPlayerTest, liveStats)
{
	this->EvalTestScript();
}
