
#include "globalincs/pstypes.h"
#include "mod_table/mod_table.h"
#include "parse/parselo.h"
#include "utils/unicode.h"

#include <gtest/gtest.h>

// \xC3\xA9 is a 2-byte character, \xE2\x82\xAC is 3 bytes, \xF0\x9F\x98\x80 is 4 bytes
class UnicodeTruncationTest : public ::testing::Test {
  protected:
	void SetUp() override
	{
		saved_unicode_mode = Unicode_text_mode;
		Unicode_text_mode = true;
	}

	void TearDown() override
	{
		Unicode_text_mode = saved_unicode_mode;
	}

  private:
	bool saved_unicode_mode = false;
};

TEST_F(UnicodeTruncationTest, truncation_length_backs_up_to_boundary)
{
	const char* two = "a\xC3\xA9" "b";
	EXPECT_EQ(unicode::truncation_length(two, 1), 1u);
	EXPECT_EQ(unicode::truncation_length(two, 2), 1u);
	EXPECT_EQ(unicode::truncation_length(two, 3), 3u);

	const char* three = "a\xE2\x82\xAC" "b";
	EXPECT_EQ(unicode::truncation_length(three, 2), 1u);
	EXPECT_EQ(unicode::truncation_length(three, 3), 1u);
	EXPECT_EQ(unicode::truncation_length(three, 4), 4u);

	const char* four = "a\xF0\x9F\x98\x80" "b";
	EXPECT_EQ(unicode::truncation_length(four, 2), 1u);
	EXPECT_EQ(unicode::truncation_length(four, 3), 1u);
	EXPECT_EQ(unicode::truncation_length(four, 4), 1u);
	EXPECT_EQ(unicode::truncation_length(four, 5), 5u);

	EXPECT_EQ(unicode::truncation_length(two, 0), 0u);
	EXPECT_EQ(unicode::truncation_length("abcdef", 3), 3u);
}

TEST_F(UnicodeTruncationTest, truncation_length_non_unicode_mode)
{
	Unicode_text_mode = false;
	EXPECT_EQ(unicode::truncation_length("a\xC3\xA9" "b", 2), 2u);
}

TEST_F(UnicodeTruncationTest, truncate_char_buffer)
{
	char buf[] = "ab\xC3\xA9" "cd";
	EXPECT_FALSE(SCP_truncate(buf, 10));
	EXPECT_STREQ(buf, "ab\xC3\xA9" "cd");

	EXPECT_TRUE(SCP_truncate(buf, 3));
	EXPECT_STREQ(buf, "ab");
}

TEST_F(UnicodeTruncationTest, truncate_copy_char_buffer)
{
	char dest[8];
	EXPECT_FALSE(SCP_truncate_copy(dest, "abc", 3));
	EXPECT_STREQ(dest, "abc");

	EXPECT_TRUE(SCP_truncate_copy(dest, "ab\xC3\xA9" "cd", 3));
	EXPECT_STREQ(dest, "ab");

	EXPECT_TRUE(SCP_truncate_copy(dest, SCP_string("abcdef"), 4));
	EXPECT_STREQ(dest, "abcd");

	// overlapping source and destination
	char overlap[] = "abcdef";
	EXPECT_TRUE(SCP_truncate_copy(overlap, overlap + 2, 3));
	EXPECT_STREQ(overlap, "cde");
}

TEST_F(UnicodeTruncationTest, truncate_copy_array_uses_size_minus_one)
{
	char dest[4];
	EXPECT_FALSE(SCP_truncate_copy(dest, "abc"));
	EXPECT_STREQ(dest, "abc");

	EXPECT_TRUE(SCP_truncate_copy(dest, "ab\xC3\xA9"));
	EXPECT_STREQ(dest, "ab");

	EXPECT_TRUE(SCP_truncate_copy(dest, SCP_string("abcdef")));
	EXPECT_STREQ(dest, "abc");

	Unicode_text_mode = false;
	EXPECT_TRUE(SCP_truncate_copy(dest, "ab\xC3\xA9"));
	EXPECT_STREQ(dest, "ab\xC3");
}

TEST(Unicode, windows1252_to_utf8)
{
	EXPECT_EQ(unicode::windows1252_to_utf8(""), "");
	EXPECT_EQ(unicode::windows1252_to_utf8("plain ~\x7F"), "plain ~\x7F");

	// same as ISO-8859-1
	EXPECT_EQ(unicode::windows1252_to_utf8("\xA0\xE9\xFF"), "\xC2\xA0\xC3\xA9\xC3\xBF");

	// differs from ISO-8859-1
	EXPECT_EQ(unicode::windows1252_to_utf8("le N\x9Cud"), "le N\xC5\x93ud");
	EXPECT_EQ(unicode::windows1252_to_utf8("\x80\x85\x92\x9F"), "\xE2\x82\xAC\xE2\x80\xA6\xE2\x80\x99\xC5\xB8");

	// undefined in Windows-1252
	EXPECT_EQ(unicode::windows1252_to_utf8("\x81"), "\xC2\x81");
}

TEST(Unicode, coerce_to_utf8)
{
	SCP_string buffer;

	coerce_to_utf8(buffer, "vers le N\x9Cud");
	EXPECT_EQ(buffer, "vers le N\xC5\x93ud");

	// already UTF-8
	coerce_to_utf8(buffer, "vers le N\xC5\x93ud");
	EXPECT_EQ(buffer, "vers le N\xC5\x93ud");
}
