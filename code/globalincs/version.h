/*
 * Copyright (C) Volition, Inc. 1999.  All rights reserved.
 *
 * All source code herein is the property of Volition, Inc. You may not sell 
 * or otherwise commercially exploit the source or things you created based on the 
 * source.
 *
*/



#ifndef __FS2_VERSIONING_HEADER_FILE
#define __FS2_VERSIONING_HEADER_FILE

#include "globalincs/vmallocator.h"

// ----------------------------------------------------------------------------------------------------------------
// VERSION DEFINES/VARS
//

// Here are the version defines.  
//	Gets displayed as MAJOR.MINOR, or 1.21 if MAJOR = 1, MINOR = 21.
//	Prior to release, MAJOR should be zero.  After release, it should be 1.  Probably never increase to 2 as that could
//	cause confusion with a sequel.
//	MINOR should increase by 1 for each minor upgrade and by 10 for major upgrades.
//	With each rev we send, we should increase MINOR.
// Version history (full version):
//		1.0	Initial US/UK release
//		1.01	Patch for Win95 volume label bug
//		1.20	German release version


// fs2_open version numbers:
//   the first version is 3.0 :-)
//   Major.Minor.Bugfix

#include "project.h"

// The GCC POSIX headers seem to think defining a common word like "major" is a good idea...
// FYI, no it isn't.
#ifdef major
#undef major
#endif
#ifdef minor
#undef minor
#endif

namespace gameversion {

struct version {
	int major = 0;
	int minor = 0;
	int build = 0;
	int revision = 0;

	version() = default;

	version(int major, int minor = 0, int build = 0, int revision = 0);

	version(const SCP_string& semver, int missing = -1);
	
	bool isValid() const;

	bool operator<(const version& other) const;
	bool operator==(const version& other) const;
	bool operator!=(const version& other) const;
	bool operator>(const version& rhs) const;
	bool operator<=(const version& rhs) const;
	bool operator>=(const version& rhs) const;
};

version parse_version();
version parse_version_inline();

// the last day (YYYYMMDD) whose changes are in the given version: the day before the latest official release at or
// below it, INT_MAX if it is newer than every release, or 0 if it is older than every release
int release_date_of(const version& v);

version get_executable_version();

/**
 * @brief Checks if the current version is at least the given version
 *
 * @param v The version to check
 *
 * @returns @c true when we are at least the given version, @c false otherwise
 */
bool check_at_least(const version& v);

/**
 * @brief Returns the string representation of the passed version
 * @param v The version to format
 * @param exclude_build Whether to exclude the build and revision numbers (i.e. only print major and minor)
 * @returns A string representation of the version number
 */
SCP_string format_version(const version& v, bool exclude_build = false);

/**
 * @brief
 * @return
 */
SCP_string get_version_string();

}


#endif
