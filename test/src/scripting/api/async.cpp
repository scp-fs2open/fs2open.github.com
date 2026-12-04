
#include "executor/global_executors.h"
#include "scripting/ScriptingTestFixture.h"

class ScriptingAsyncTest : public test::scripting::ScriptingTestFixture {
  public:
	ScriptingAsyncTest() : test::scripting::ScriptingTestFixture(INIT_CFILE) { pushModDir("async"); }
};

class ScriptingAsyncPromiseTest : public ScriptingAsyncTest {
  public:
	ScriptingAsyncPromiseTest() { pushModDir("promise"); }
};

TEST_F(ScriptingAsyncPromiseTest, callWithNonFunction)
{
	ASSERT_THROW(this->EvalTestScript(), os::dialogs::LuaErrorException);
}

TEST_F(ScriptingAsyncPromiseTest, callResolveTwice)
{
	ASSERT_THROW(this->EvalTestScript(), os::dialogs::LuaErrorException);
}

TEST_F(ScriptingAsyncPromiseTest, callRejectTwice)
{
	ASSERT_THROW(this->EvalTestScript(), os::dialogs::LuaErrorException);
}

TEST_F(ScriptingAsyncPromiseTest, callBothResolveReject)
{
	ASSERT_THROW(this->EvalTestScript(), os::dialogs::LuaErrorException);
}

TEST_F(ScriptingAsyncPromiseTest, resolveWithValues)
{
	this->EvalTestScript();
}

TEST_F(ScriptingAsyncPromiseTest, catchErrors)
{
	this->EvalTestScript();
}

TEST_F(ScriptingAsyncPromiseTest, thenCatchChains)
{
	this->EvalTestScript();
}

class ScriptingAsyncRunTest : public ScriptingAsyncTest {
  public:
	ScriptingAsyncRunTest() { pushModDir("run"); }
};

TEST_F(ScriptingAsyncRunTest, runWithoutAwait)
{
	this->EvalTestScript();
}

TEST_F(ScriptingAsyncRunTest, runWithResolvedAwait)
{
	this->EvalTestScript();
}

TEST_F(ScriptingAsyncRunTest, runWithErroredAwait)
{
	this->EvalTestScript();
}

// assumes no earlier test left the game state stack running; a test that starts it has to tear it down
TEST_F(ScriptingAsyncRunTest, runOnFrameExecutorWithoutGameState)
{
	this->EvalTestScript();

	executor::OnFrameExecutor->process();

	ASSERT_TRUE(_state->EvalString("assert(function_was_run and asyncPromise:isResolved())"));
}
