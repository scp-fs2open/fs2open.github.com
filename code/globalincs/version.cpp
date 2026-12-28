/*
 * Copyright (C) Volition, Inc. 1999.  All rights reserved.
 *
 * All source code herein is the property of Volition, Inc. You may not sell 
 * or otherwise commercially exploit the source or things you created based on the 
 * source.
 *
*/

#include "globalincs/version.h"
#include "globalincs/pstypes.h"
#include "graphics/2d.h"

#include "parse/parselo.h"

#include <climits>

namespace gameversion {

bool check_at_least(const version& v) {
	return get_executable_version() >= v;
}

SCP_string format_version(const version& v, bool exclude_build) {
	SCP_stringstream ss;

	ss << v.major << "." << v.minor;

	if (!exclude_build) {
		ss << "." << v.build;

		if (v.revision != 0) {
			ss << "." << v.revision;
		}
	}

	return ss.str();
}
version parse_version() {
	version v;

	required_string("+Major:");
	stuff_int(&v.major);

	required_string("+Minor:");
	stuff_int(&v.minor);

	required_string("+Build:");
	stuff_int(&v.build);

	if (optional_string("+Revision:")) {
		stuff_int(&v.revision);
	}

	return v;
}
version parse_version_inline() {
	SCP_string input;
	stuff_string(input, F_RAW);

	return version(std::move(input), 0);
}
version get_executable_version() {
	version v;
	v.major = FS_VERSION_MAJOR;
	v.minor = FS_VERSION_MINOR;
	v.build = FS_VERSION_BUILD;
	v.revision = FS_VERSION_REVIS;

	return v;
}

namespace {

// an official release and the day it was published (YYYYMMDD)
struct release
{
	version ver;
	int date;
};

// every official release, oldest first
const SCP_vector<release> Release_history =
{
	{ version(3, 2, 0), 20020813 },
	{ version(3, 3, 0), 20021110 },
	{ version(3, 4, 0), 20030101 },
	{ version(3, 5, 0), 20030302 },
	{ version(3, 5, 1), 20030314 },
	{ version(3, 5, 3), 20030408 },
	{ version(3, 5, 5), 20030907 },
	{ version(3, 6, 0), 20040601 },
	{ version(3, 6, 5), 20041225 },
	{ version(3, 6, 7), 20050919 },
	{ version(3, 6, 9), 20070101 },
	{ version(3, 6, 10), 20090719 },
	{ version(3, 6, 11), 20090719 },
	{ version(3, 6, 12), 20100413 },
	{ version(3, 6, 13), 20100529 },
	{ version(3, 6, 14), 20121023 },
	{ version(3, 6, 15), 20121025 },
	{ version(3, 6, 16), 20130201 },
	{ version(3, 6, 18), 20130301 },
	{ version(3, 6, 19), 20130301 },
	{ version(3, 7, 0), 20130901 },
	{ version(3, 7, 1), 20130901 },
	{ version(3, 7, 2), 20150423 },
	{ version(3, 7, 3), 20150423 },
	{ version(3, 7, 4), 20160704 },
	{ version(3, 7, 5), 20160704 },
	{ version(3, 8, 0), 20170822 },
	{ version(19, 0, 0), 20200125 },
	{ version(21, 0, 0), 20210127 },
	{ version(21, 2, 0), 20210503 },
	{ version(21, 4, 0), 20210927 },
	{ version(22, 0, 0), 20220401 },
	{ version(22, 2, 0), 20220901 },
	{ version(23, 0, 0), 20230211 },
	{ version(23, 2, 0), 20231013 },
	{ version(23, 2, 1), 20231103 },
	{ version(24, 0, 0), 20240225 },
	{ version(24, 0, 1), 20240417 },
	{ version(24, 0, 2), 20240518 },
	{ version(24, 2, 0), 20241027 },
	{ version(25, 0, 0), 20260209 },
	{ version(25, 0, 1), 20260503 },
	{ version(26, 0, 0), 20260703 },
	{ version(26, 0, 1), 20260915 },
	{ version(26, 2, 0), 20261102 },
};

}

int release_date_of(const version& v)
{
	if (v > Release_history.back().ver)
		return INT_MAX;

	// a release has every change made before its day, so the day before is the last one in it; as YYYYMMDD this
	// can be a day that does not exist (20070100), which still orders correctly against every real day
	for (auto it = Release_history.rbegin(); it != Release_history.rend(); ++it)
		if (it->ver <= v)
			return it->date - 1;

	return 0;
}

version::version(int major_in, int minor_in, int build_in, int revision_in) :
	major(major_in), minor(minor_in), build(build_in), revision(revision_in) {
}

version::version(const SCP_string& semver, int missing) : major(missing), minor(missing), build(missing), revision(missing) {
	int i = 0;
	auto str = semver;
	int has_fields = 0;
	while (i <= 4) {
		size_t pos = str.find_first_of('.');
		SCP_string ver;
		if (pos != SCP_string::npos) {
			ver = str.substr(0, pos);
			str.erase(0, pos + 1);
		}
		else {
			ver = str;
			str.clear();
		}

		if (!ver.empty() && std::find_if(ver.begin(), ver.end(), [](char c) { return !std::isdigit(c, SCP_default_locale); }) == ver.end()) {
			switch (has_fields) {
			case 0:
				major = std::stoi(ver.c_str());
				++has_fields;
				break;
			case 1:
				minor = std::stoi(ver.c_str());
				++has_fields;
				break;
			case 2:
				build = std::stoi(ver.c_str());
				++has_fields;
				break;
			case 3:
				revision = std::stoi(ver.c_str());
			++has_fields;
				break;
			default:
				Assertion(false, "Version parsing broken, get a coder!");
				break;
			}
		}
		else 
			break; //Break out of the loop if the first string is not a digit.
		
		i++;
	}
}

bool version::isValid() const { return major != 0 || minor != 0 || build != 0 || revision != 0; }
bool version::operator<(const version& v) const {

	if (major < v.major) {
		return true;
	}
	if (major > v.major) {
		// Major is greater than the given version => the rest doesn't matter
		return false;
	}
	// major is now equal to our major version

	if (minor < v.minor) {
		return true;
	}
	if (minor > v.minor) {
		// Minor is greater than the given version => the rest doesn't matter
		return false;
	}
	// minor is now equal to our minor version

	if (build < v.build) {
		return true;
	}
	if (build > v.build) {
		// build is greater than the given version => the rest doesn't matter
		return false;
	}
	// build is now equal to our build version

	if (revision == 0 || v.revision == 0) {
		// Special case, if there is no revision info, then the versions are equal which means they are not less than each other
		return false;
	}

	if (revision < v.revision) {
		return true;
	}
	if (revision > v.revision) {
		// build is greater than the given version => the rest doesn't matter
		return false;
	}

	// revision is now equal to our revision version
	return false;
}
bool version::operator==(const version& other) const {
	if (major == other.major && minor == other.minor && build == other.build) {
		if (revision == 0 || other.revision == 0) {
			// Zero revisions always means that these are equal
			return true;
		}

		return revision == other.revision;
	}

	return false;
}
bool version::operator>(const version& other) const {
	return other < *this;
}
bool version::operator<=(const version& other) const {
	return !(other < *this);
}
bool version::operator>=(const version& other) const {
	return !(*this < other);
}
bool version::operator!=(const version& other) const {
	return !(*this == other);
}

SCP_string get_version_string()
{
	SCP_string str;

	sprintf(str, "FreeSpace 2 Open v%s", FS_VERSION_FULL);

#ifndef NDEBUG
	str += " Debug";
#endif

	// Lets get some more info in here
	str += " ";
	str += gr_render_api_name(gr_screen.mode);
	#ifdef USE_OPENGL_ES
	if (gr_screen.mode == GraphicsAPI::OpenGL) {
		str += " ES";
	}
	#endif

	return str;
}
}
