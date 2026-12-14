
#include <gtest/gtest.h>

#include <parse/parselo.h>

#include "util/FSTestFixture.h"

class ParseloTest : public test::FSTestFixture {
 public:
	ParseloTest() : test::FSTestFixture(INIT_MOD_TABLE | INIT_CFILE) {
		pushModDir("parselo");
	}

 protected:
	void SetUp() override {
		test::FSTestFixture::SetUp();
	}
	void TearDown() override {
		stop_parse();

		test::FSTestFixture::TearDown();
	}
};

TEST_F(ParseloTest, parse_pausing) {
	read_file_text("test.tbl", CF_TYPE_TABLES);
	reset_parse();

	// Consume a token
	required_string("#Start");

	char file_text[1024];
	char file_text_raw[1024];

	memset(file_text, 0, sizeof(file_text));
	memset(file_text_raw, 0, sizeof(file_text_raw));

	{
		// Now pause parsing and read the nested file into our own buffers so the outer parse is not disturbed
		PauseParseGuard guard(file_text, "test2.tbl");
		read_file_text("test2.tbl", CF_TYPE_TABLES, file_text, file_text_raw);	// NOLINT(readability-suspicious-call-argument)

		// Line numbers should be relative to the nested file, which requires
		// Parse_text to track the buffer containing Mp
		required_string("#Begin");
		EXPECT_EQ(get_line_num(), 1);
		required_string("#End");
		EXPECT_EQ(get_line_num(), 2);
	}

	// We should be back in the original file
	EXPECT_STREQ(Current_filename, "test.tbl");
	required_string("$Token:");
	EXPECT_EQ(get_line_num(), 3);
	required_string("+OtherToken:");
	required_string("#End");
}

TEST_F(ParseloTest, parse_pausing_exception_restores_state) {
	read_file_text("test.tbl", CF_TYPE_TABLES);
	reset_parse();

	required_string("#Start");

	char file_text[1024];
	char file_text_raw[1024];

	memset(file_text, 0, sizeof(file_text));
	memset(file_text_raw, 0, sizeof(file_text_raw));

	bool caught = false;
	try {
		PauseParseGuard guard(file_text, "test2.tbl");
		read_file_text("test2.tbl", CF_TYPE_TABLES, file_text, file_text_raw);	// NOLINT(readability-suspicious-call-argument)
		required_string("#Begin");
		throw parse::ParseException("simulated parse failure");
	} catch (const parse::ParseException&) {
		caught = true;
	}
	ASSERT_TRUE(caught);

	// The guard's destructor should have restored the outer file during stack unwinding
	EXPECT_STREQ(Current_filename, "test.tbl");
	required_string("$Token:");
	required_string("+OtherToken:");
	required_string("#End");
}

TEST_F(ParseloTest, parse_pausing_early_unpause) {
	read_file_text("test.tbl", CF_TYPE_TABLES);
	reset_parse();

	required_string("#Start");

	{
		// Bookmark the current position for lookahead
		PauseParseGuard guard(Mp, Current_filename);
		required_string("$Token:");

		// Lookahead stays in the original buffer, so line numbers are still relative to it
		EXPECT_EQ(get_line_num(), 3);

		// Rewind to the bookmarked position
		guard.unpause();

		// A second unpause is a silent no-op
		guard.unpause();
	}	// ...and so is the destructor

	// The lookahead should have been rewound, so the token is still pending
	required_string("$Token:");
	required_string("+OtherToken:");
	required_string("#End");
}

TEST_F(ParseloTest, parse_pausing_nested) {
	read_file_text("test.tbl", CF_TYPE_TABLES);
	reset_parse();

	required_string("#Start");

	{
		PauseParseGuard outer(Mp, Current_filename);
		required_string("$Token:");

		{
			char inner_text[] = "#Begin\n#End\n";
			PauseParseGuard inner(inner_text, "inner");
			required_string("#Begin");
			required_string("#End");
			EXPECT_EQ(get_line_num(), 2);
			EXPECT_STREQ(Current_filename, "inner");
		}

		// The inner guard should have restored the outer guard's lookahead state
		EXPECT_STREQ(Current_filename, "test.tbl");
		required_string("+OtherToken:");
		EXPECT_EQ(get_line_num(), 4);
	}

	// The outer guard should have rewound to its bookmarked position
	required_string("$Token:");
	required_string("+OtherToken:");
	required_string("#End");
}

TEST_F(ParseloTest, utf8_with_bom) {
	read_file_text("bom_test.tbl", CF_TYPE_TABLES);
	reset_parse();

	SCP_string content;
	stuff_string(content, F_NAME);

	ASSERT_STREQ(content.c_str(), "Hello World");
}

TEST(ParseloUtilTest, drop_trailing_whitespace_cstr) {
	char test_str[256];

	strcpy_s(test_str, "Test string       ");
	drop_trailing_white_space(test_str);
	ASSERT_STREQ(test_str, "Test string");

	strcpy_s(test_str, "Test string");
	drop_trailing_white_space(test_str);
	ASSERT_STREQ(test_str, "Test string");

	strcpy_s(test_str, "       ");
	drop_trailing_white_space(test_str);
	ASSERT_STREQ(test_str, "");
}

TEST(ParseloUtilTest, drop_trailing_whitespace) {
	SCP_string test_str;

	test_str = "Test string       ";
	drop_trailing_white_space(test_str);
	ASSERT_EQ(test_str, "Test string");

	test_str = "Test string";
	drop_trailing_white_space(test_str);
	ASSERT_EQ(test_str, "Test string");

	test_str = "       ";
	drop_trailing_white_space(test_str);
	ASSERT_EQ(test_str, "");
}

TEST(ParseloUtilTest, drop_leading_whitespace_cstr) {
	char test_str[256];

	strcpy_s(test_str, "          Test string");
	drop_leading_white_space(test_str);
	ASSERT_STREQ(test_str, "Test string");

	strcpy_s(test_str, "Test string");
	drop_leading_white_space(test_str);
	ASSERT_STREQ(test_str, "Test string");

	strcpy_s(test_str, "       ");
	drop_leading_white_space(test_str);
	ASSERT_STREQ(test_str, "");
}

TEST(ParseloUtilTest, drop_leading_whitespace) {
	SCP_string test_str;

	test_str = "          Test string";
	drop_leading_white_space(test_str);
	ASSERT_EQ(test_str, "Test string");

	test_str = "Test string";
	drop_leading_white_space(test_str);
	ASSERT_EQ(test_str, "Test string");

	test_str = "       ";
	drop_leading_white_space(test_str);
	ASSERT_EQ(test_str, "");
}

TEST(ParseloUtilTest, drop_whitespace_cstr) {
	char test_str[256];

	strcpy_s(test_str, "          Test string          ");
	drop_white_space(test_str);
	ASSERT_STREQ(test_str, "Test string");

	strcpy_s(test_str, "Test string          ");
	drop_white_space(test_str);
	ASSERT_STREQ(test_str, "Test string");

	strcpy_s(test_str, "              Test string");
	drop_white_space(test_str);
	ASSERT_STREQ(test_str, "Test string");

	strcpy_s(test_str, "Test string");
	drop_white_space(test_str);
	ASSERT_STREQ(test_str, "Test string");

	strcpy_s(test_str, "       ");
	drop_white_space(test_str);
	ASSERT_STREQ(test_str, "");
}

TEST(ParseloUtilTest, drop_whitespace) {
	SCP_string test_str;

	test_str = "          Test string";
	drop_white_space(test_str);
	ASSERT_EQ(test_str, "Test string");

	test_str = "Test string                   ";
	drop_white_space(test_str);
	ASSERT_EQ(test_str, "Test string");

	test_str = "                       Test string";
	drop_white_space(test_str);
	ASSERT_EQ(test_str, "Test string");

	test_str = "Test string";
	drop_white_space(test_str);
	ASSERT_EQ(test_str, "Test string");

	test_str = "       ";
	drop_white_space(test_str);
	ASSERT_EQ(test_str, "");
}

TEST_F(ParseloTest, string_list_missing_paren_at_eof) {
	read_file_text("string_list.tbl", CF_TYPE_TABLES);
	reset_parse();

	SCP_vector<SCP_string> strings;
	try {
		stuff_string_list(strings);
		FAIL() << "a string list cut off at the end of the file was accepted";
	} catch (const os::dialogs::ErrorException& e) {
		EXPECT_NE(SCP_string(e.what()).find("Reached the end of the file"), SCP_string::npos) << e.what();
		EXPECT_NE(SCP_string(e.what()).find("Expected ')'"), SCP_string::npos) << e.what();
	}
}

TEST_F(ParseloTest, bool_list_missing_paren_at_eof) {
	read_file_text("bool_list.tbl", CF_TYPE_TABLES);
	reset_parse();

	bool bools[4];
	try {
		stuff_bool_list(bools, 4);
		FAIL() << "a bool list cut off at the end of the file was accepted";
	} catch (const os::dialogs::ErrorException& e) {
		EXPECT_NE(SCP_string(e.what()).find("Reached the end of the file"), SCP_string::npos) << e.what();
		EXPECT_NE(SCP_string(e.what()).find("Expected ')'"), SCP_string::npos) << e.what();
	}
}

TEST_F(ParseloTest, closed_string_list_at_eof) {
	read_file_text("string_list.tbl", CF_TYPE_TABLES);
	reset_parse();

	SCP_vector<SCP_string> strings;
	ASSERT_NO_THROW(stuff_string_list(strings));
	ASSERT_EQ(strings.size(), 2u);
	EXPECT_EQ(strings[0], "one");
	EXPECT_EQ(strings[1], "two");
}

TEST_F(ParseloTest, closed_bool_list_at_eof) {
	read_file_text("bool_list.tbl", CF_TYPE_TABLES);
	reset_parse();

	bool bools[4] = {false, false, false, false};
	size_t count = 0;
	ASSERT_NO_THROW(count = stuff_bool_list(bools, 4));
	ASSERT_EQ(count, 2u);
	EXPECT_TRUE(bools[0]);
	EXPECT_FALSE(bools[1]);
}
