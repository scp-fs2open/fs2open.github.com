
#include "scripting/api/libs/cfile.h"

#include "scripting/ScriptingTestFixture.h"

class FileLimitsTest : public test::scripting::ScriptingTestFixture {
  public:
	FileLimitsTest() : test::scripting::ScriptingTestFixture(INIT_CFILE | INIT_MOD_TABLE) { pushModDir("filelimits"); }
};

TEST_F(FileLimitsTest, standardLibraries) { this->EvalTestScript(); }

TEST_F(FileLimitsTest, cfile) { this->EvalTestScript(); }

TEST_F(FileLimitsTest, parse) { this->EvalTestScript(); }

TEST_F(FileLimitsTest, fullPath)
{
	const SCP_string file = SCP_string("[[") + TEST_DATA_PATH + "/scripting/data/scripts/assert.lua]]";

	EXPECT_TRUE(_state->EvalString(("assert(not cf.openFile(" + file + ", 'r', ''):isValid())").c_str(), "openFile"));
	EXPECT_TRUE(_state->EvalString(("assert(not cf.fileExists(" + file + ", ''))").c_str(), "fileExists"));
}

TEST(ScriptFilenameTest, names)
{
	using ::scripting::api::script_filename_allowed;

	for (const char* name : {"save.cfg", "Alpha 1.. final.txt", ".hidden", "a..b", "taglog_12:30.txt"}) {
		EXPECT_TRUE(script_filename_allowed(name, true)) << name;
		EXPECT_TRUE(script_filename_allowed(name, false)) << name;
	}

	for (const char* name : {"sub/save.cfg", "sub\\save.cfg", "./save.cfg", "sub/a..b/save.cfg"}) {
		EXPECT_TRUE(script_filename_allowed(name, true)) << name;
		EXPECT_FALSE(script_filename_allowed(name, false)) << name;
	}

	for (const char* name : {"/save.cfg", "\\save.cfg", "//host/save.cfg", "C:\\save.cfg", "C:save.cfg", "..", "../save.cfg", "..\\save.cfg", "sub/../../save.cfg", "sub\\..\\..\\save.cfg", ".. /save.cfg", "... \\save.cfg", "sub/.."}) {
		EXPECT_FALSE(script_filename_allowed(name, true)) << name;
		EXPECT_FALSE(script_filename_allowed(name, false)) << name;
	}
}
