//
//

#include <gtest/gtest.h>

#include <climits>

#include "globalincs/version.h"

using namespace gameversion;

TEST(VersionTest, equal_version) {
	ASSERT_TRUE(version(1, 2, 3, 4) == version(1, 2, 3, 4));
	ASSERT_TRUE(version(1, 2, 3, 0) == version(1, 2, 3, 20));

	ASSERT_FALSE(version(1, 2, 3, 4) != version(1, 2, 3, 4));
}

TEST(VersionTest, inequal_version) {
	ASSERT_TRUE(version(1, 2, 3, 4) != version(4, 3, 2, 1));

	ASSERT_FALSE(version(1, 2, 3, 4) == version(4, 3, 2, 1));
	ASSERT_FALSE(version(1, 2, 3, 0) == version(4, 3, 2, 0));
}

TEST(VersionTest, lesser_version) {
	ASSERT_TRUE(version(2, 0, 0, 0) < version(3, 0, 0, 0));
	ASSERT_TRUE(version(2, 1, 0, 0) < version(2, 2, 0, 0));
	ASSERT_TRUE(version(2, 1, 0, 0) < version(2, 1, 1, 0));
	ASSERT_TRUE(version(2, 1, 0, 1) < version(2, 1, 0, 2));

	ASSERT_FALSE(version(2, 1, 0, 0) < version(2, 1, 0, 1)); // Special case, no revision
	ASSERT_FALSE(version(2, 0, 0, 0) < version(2, 0, 0, 0));
	ASSERT_FALSE(version(2, 0, 0, 0) < version(1, 0, 0, 0));
}

TEST(VersionTest, version_parse) {
	ASSERT_TRUE(version("1.2.3") == version(1, 2, 3, -1));
	ASSERT_TRUE(version("1.2.invalid") == version(1, 2, -1, -1));
	ASSERT_TRUE(version("invalid", 0) == version(0, 0, 0, 0));
	ASSERT_TRUE(version("1.2.3.-5") == version(1, 2, 3, -1));
	ASSERT_TRUE(version("1") == version(1, -1, -1, -1));
}

TEST(VersionTest, release_date_of)
{
	ASSERT_EQ(release_date_of(version(3, 7, 4)), 20160703);
	ASSERT_EQ(release_date_of(version(3, 6, 8)), 20050918);	// between releases: the one below it, 3.6.7
	ASSERT_EQ(release_date_of(version(26, 2, 0)), 20261101);
	ASSERT_EQ(release_date_of(version(99, 0, 0)), INT_MAX);	// newer than every release
	ASSERT_EQ(release_date_of(version(2, 0, 0)), 0);        // older than every release
}
