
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

TEST_F(FileLimitsTest, rootAndDataFolder)
{
	for (int type : {CF_TYPE_ROOT, CF_TYPE_DATA}) {
		const SCP_string folder = (type == CF_TYPE_ROOT) ? "'/'" : "'data'";

		// a script can't make this file itself
		auto file = cfopen("fso_limits.dat", "wb", type);
		ASSERT_NE(nullptr, file);
		cfclose(file);

		EXPECT_TRUE(_state->EvalString(("assert(not cf.deleteFile('fso_limits.dat', " + folder + "))").c_str(), "deleteFile"));
		EXPECT_TRUE(_state->EvalString(("assert(not cf.renameFile('fso_limits.dat', 'fso_limits.txt', " + folder + "))").c_str(), "renameFile"));
		EXPECT_TRUE(_state->EvalString(("assert(not cf.openFile('fso_limits.dat', 'a', " + folder + "):isValid())").c_str(), "openFile"));

		EXPECT_TRUE(cf_delete("fso_limits.dat", type));
	}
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
