#include <gtest/gtest.h>

#include "cfile/cfile.h"
#include "missioneditor/common.h"
#include "parse/parselo.h"

#include "util/FSTestFixture.h"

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
		return read_mission_identity(_path.c_str(), created, &name);
	}

	SCP_string created;
	SCP_string name;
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
