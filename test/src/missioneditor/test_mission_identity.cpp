#include <gtest/gtest.h>

#include "cfile/cfile.h"
#include "missioneditor/common.h"
#include "parse/parselo.h"

#include "util/FSTestFixture.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

class MissionIdentityTest : public test::FSTestFixture {
 public:
	MissionIdentityTest() : test::FSTestFixture(INIT_CFILE) {}

 protected:
	void TearDown() override {
		std::remove(_path.c_str());
		test::FSTestFixture::TearDown();
	}

	bool read(const std::string& contents) {
		_path = testing::TempDir() + "mission_identity_test.fs2";
		std::ofstream(_path, std::ios::binary) << contents;
		return read_mission_identity(_path.c_str(), created, &name, &autosave);
	}

	SCP_string created;
	SCP_string name;
	mission_autosave_info autosave;
	std::string _path;
};

static const std::string Header = "#Mission Info\r\n\r\n$Version: 0.10\r\n$Name:  XSTR(\"Two Words\", 505)\r\n"
								  "$Author: Someone\r\n$Created: 04/15/99 at 10:36:45\r\n$Modified: 05/01/99 at 11:00:00\r\n";

TEST_F(MissionIdentityTest, reads_the_stamp_and_name) {
	ASSERT_TRUE(read(Header));
	ASSERT_EQ(created, "04/15/99 at 10:36:45");
	ASSERT_EQ(name, "Two Words");
}

TEST_F(MissionIdentityTest, ignores_the_required_version) {
	auto newer = Header;
	newer.replace(newer.find("0.10"), 4, "99.0.0");
	ASSERT_TRUE(read(newer));
	ASSERT_EQ(created, "04/15/99 at 10:36:45");
}

TEST_F(MissionIdentityTest, reads_the_autosave_info) {
	// a path can hold characters that start comments
	ASSERT_TRUE(read("#Autosave Info\r\n\r\n$Source File: \"C:\\missions\\A; B /* C.fs2\"\r\n$Source Time: 1798500000\r\n"
					 "$Unsaved Changes: YES\r\n\r\n#End Autosave Info\r\n\r\n" + Header));
	EXPECT_TRUE(autosave.found);
	EXPECT_EQ(autosave.source_file, "C:\\missions\\A; B /* C.fs2");
	EXPECT_EQ(autosave.source_time, static_cast<time_t>(1798500000));
	EXPECT_TRUE(autosave.unsaved_changes);
	EXPECT_EQ(created, "04/15/99 at 10:36:45");
	EXPECT_EQ(name, "Two Words");
}

TEST_F(MissionIdentityTest, reads_the_autosave_info_after_loose_text) {
	ASSERT_TRUE(read("some loose text\r\n#Autosave Info\r\n\r\n$Source Time: 5\r\n$Unsaved Changes: YES\r\n\r\n#End Autosave Info\r\n\r\n" + Header));
	EXPECT_TRUE(autosave.found);
	EXPECT_EQ(autosave.source_time, static_cast<time_t>(5));
	EXPECT_EQ(name, "Two Words");
}

// FRED records paths with the native separator, but Qt gives us '/' on Windows too.  cfile only accepts the native
// separator in an absolute path, so both spellings have to name the same file.
TEST_F(MissionIdentityTest, treats_both_separators_alike) {
	ASSERT_TRUE(read(Header));
	std::string forward_path = _path;
	std::replace(forward_path.begin(), forward_path.end(), '\\', '/');

	const time_t native_time = mission_file_time(_path.c_str());
	ASSERT_NE(native_time, static_cast<time_t>(0));
	EXPECT_EQ(mission_file_time(forward_path.c_str()), native_time);
	EXPECT_TRUE(mission_paths_match(forward_path.c_str(), _path.c_str()));
}

// All but the empty one would end the program in the mission parser
TEST_F(MissionIdentityTest, refuses_damaged_headers) {
	ASSERT_FALSE(read(""));
	ASSERT_FALSE(read(std::string(4096, '\0')));
	ASSERT_FALSE(read(Header.substr(0, Header.find("$Created:"))));
}

// Saving takes the open mission's comments from Parse_text_raw
TEST_F(MissionIdentityTest, leaves_the_open_missions_text_alone) {
	ASSERT_TRUE(read("; a comment of the open mission\r\n" + Header));
	read_file_text(_path.c_str());
	reset_parse();
	const SCP_string open_mission = Parse_text_raw;
	const char* position = Mp;

	ASSERT_TRUE(read(Header));
	EXPECT_EQ(open_mission, Parse_text_raw);
	EXPECT_EQ(position, Mp);
	stop_parse();
}
