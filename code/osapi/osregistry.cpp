/*
* Copyright (C) Volition, Inc. 1999.  All rights reserved.
*
* All source code herein is the property of Volition, Inc. You may not sell
* or otherwise commercially exploit the source or things you created based on the
* source.
*
*/

#include "globalincs/pstypes.h"
#include "osapi/osregistry.h"
#include "osapi/osapi.h"
#include "cmdline/cmdline.h"
#include "osregistry.h"
#include "utils/encoding.h"

#include <SDL3/SDL_filesystem.h>

#ifdef WIN32
#include <windows.h>
// Stupid Microsoft is not able to fix a simple compile warning: https://connect.microsoft.com/VisualStudio/feedback/details/1342304/level-1-compiler-warnings-in-windows-sdk-shipped-with-visual-studio
#pragma warning(push)
#pragma warning(disable: 4091) // ignored on left of '' when no variable is declared
#pragma warning(pop)
#include <sddl.h>
#endif

bool Ingame_options_save_found = true;

namespace
{
	// ------------------------------------------------------------------------------------------------------------
	// REGISTRY FUNCTIONS
	//

	char szCompanyName[128] = "Volition";
	char szAppName[128] = "FreeSpace2";

	int Os_reg_inited = 0;

#ifdef WIN32
	// os registry functions -------------------------------------------------------------

	// This code is needed for compatibility with the old windows registry
	bool get_user_sid(SCP_string& outStr)
	{
		HANDLE hToken = nullptr;
		if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken) == FALSE)
		{
			mprintf(("Failed to get process token! Error Code: %d\n", (int)GetLastError()));

			return false;
		}

		DWORD dwBufferSize;
		GetTokenInformation(hToken, TokenUser, nullptr, 0, &dwBufferSize);

		PTOKEN_USER ptkUser = (PTOKEN_USER) new byte[dwBufferSize];

		if (GetTokenInformation(hToken, TokenUser, ptkUser, dwBufferSize, &dwBufferSize))
		{
			CloseHandle(hToken);
		}

		if (IsValidSid(ptkUser->User.Sid) == FALSE)
		{
			mprintf(("Invalid SID structure detected!\n"));

			delete[] ptkUser;
			return false;
		}

		LPTSTR sidName = nullptr;
		if (ConvertSidToStringSid(ptkUser->User.Sid, &sidName) == 0)
		{
			mprintf(("Failed to convert SID structure to string! Error Code: %d\n", (int)GetLastError()));

			delete[] ptkUser;
			return false;
		}

		outStr.assign(sidName);

		LocalFree(sidName);
		delete[](byte*) ptkUser;

		return true;
	}

	bool needsWOW64()
	{
#if IS_64BIT
		// 64-bit application always use the Wow6432Node
		return true;
#else
		BOOL bIsWow64 = FALSE;
		if (!IsWow64Process(GetCurrentProcess(), &bIsWow64))
		{
			mprintf(("Failed to determine if we run under Wow64, registry configuration may fail!\n"));
			return false;
		}

		return bIsWow64 == TRUE;
#endif
	}

	HKEY get_registry_keyname(char* out_keyname, const char* section, bool alternate_path) {
		if (!alternate_path) {
			// Use the original registry path, sometimes breaks for no reason which can be fixed by the code below
			if (section) {
				sprintf(out_keyname, "Software\\%s\\%s\\%s", szCompanyName, szAppName, section);
			}
			else {
				sprintf(out_keyname, "Software\\%s\\%s", szCompanyName, szAppName);
			}
			return HKEY_LOCAL_MACHINE;
		}

		static bool userSIDInitialized = false;
		static bool userSIDValid = false;
		static SCP_string userSID;

		// Every compiler from Visual Studio 2008 onward should have support for UAC
		if (!userSIDInitialized)
		{
			OSVERSIONINFO versionInfo;
			versionInfo.dwOSVersionInfoSize = sizeof(OSVERSIONINFO);
			GetVersionEx(&versionInfo);

			// Windows Vista is 6.0 which is the first version requiring this
			if (versionInfo.dwMajorVersion >= 6)
			{
				userSIDValid = get_user_sid(userSID);
			}
			userSIDInitialized = true;
		}
#if !defined(_MSC_VER) || _MSC_VER >= 1400
		if (userSIDValid)
		{
			if (needsWOW64())
			{
				if (section) {
					sprintf(out_keyname, "%s_Classes\\VirtualStore\\MACHINE\\SOFTWARE\\WOW6432Node\\%s\\%s\\%s", userSID.c_str(), szCompanyName, szAppName, section);
				}
				else {
					sprintf(out_keyname, "%s_Classes\\VirtualStore\\MACHINE\\SOFTWARE\\WOW6432Node\\%s\\%s", userSID.c_str(), szCompanyName, szAppName);
				}
			}
			else
			{
				if (section) {
					sprintf(out_keyname, "%s_Classes\\VirtualStore\\MACHINE\\SOFTWARE\\%s\\%s\\%s", userSID.c_str(), szCompanyName, szAppName, section);
				}
				else {
					sprintf(out_keyname, "%s_Classes\\VirtualStore\\MACHINE\\SOFTWARE\\%s\\%s", userSID.c_str(), szCompanyName, szAppName);
				}
			}

			return HKEY_USERS;
		}
		else
		{
			// This will probably fail
			if (section) {
				sprintf(out_keyname, "Software\\%s\\%s\\%s", szCompanyName, szAppName, section);
			}
			else {
				sprintf(out_keyname, "Software\\%s\\%s", szCompanyName, szAppName);
			}

			return HKEY_LOCAL_MACHINE;
		}
#else
		if (section) {
			sprintf(out_keyname, "Software\\%s\\%s\\%s", szCompanyName, szAppName, section);
		}
		else {
			sprintf(out_keyname, "Software\\%s\\%s", szCompanyName, szAppName);
		}

		return HKEY_LOCAL_MACHINE;
#endif
	}

	void registry_write_string(const char *section, const char *name, const char *value)
	{
		HKEY hKey = nullptr;
		DWORD dwDisposition;
		char keyname[1024];
		LONG lResult;

		if (!Os_reg_inited) {
			return;
		}

		HKEY useHKey = get_registry_keyname(keyname, section, Cmdline_alternate_registry_path);

		lResult = RegCreateKeyEx(useHKey,						// Where to add it
			keyname,					// name of key
			0,						// DWORD reserved
			nullptr,						// Object class
			REG_OPTION_NON_VOLATILE,	// Save to disk
			KEY_ALL_ACCESS,				// Allows all changes
			nullptr,						// Default security attributes
			&hKey,						// Location to store key
			&dwDisposition);			// Location to store status of key

		if (lResult != ERROR_SUCCESS) {
			goto Cleanup;
		}

		if (!name) {
			goto Cleanup;
		}

		lResult = RegSetValueEx(hKey,					// Handle to key
			name,					// The values name
			0,						// DWORD reserved
			REG_SZ,					// null terminated string
			(CONST BYTE *)value,	// value to set
			(DWORD)(strlen(value) + 1));	// How many bytes to set

		if (lResult != ERROR_SUCCESS) {
			goto Cleanup;
		}


	Cleanup:
		if (hKey)
			RegCloseKey(hKey);
	}

	void registry_write_uint(const char *section, const char *name, uint value)
	{
		HKEY hKey = nullptr;
		DWORD dwDisposition;
		char keyname[1024];
		LONG lResult;

		if (!Os_reg_inited) {
			return;
		}

		HKEY useHKey = get_registry_keyname(keyname, section, Cmdline_alternate_registry_path);

		lResult = RegCreateKeyEx(useHKey,						// Where to add it
			keyname,					// name of key
			0,							// DWORD reserved
			nullptr,						// Object class
			REG_OPTION_NON_VOLATILE,	// Save to disk
			KEY_ALL_ACCESS,				// Allows all changes
			nullptr,						// Default security attributes
			&hKey,						// Location to store key
			&dwDisposition);			// Location to store status of key

		if (lResult != ERROR_SUCCESS) {
			goto Cleanup;
		}

		if (!name) {
			goto Cleanup;
		}

		lResult = RegSetValueEx(hKey,					// Handle to key
			name,					// The values name
			0,						// DWORD reserved
			REG_DWORD,				// null terminated string
			(CONST BYTE *)&value,	// value to set
			4);						// How many bytes to set

		if (lResult != ERROR_SUCCESS) {
			goto Cleanup;
		}

	Cleanup:
		if (hKey)
			RegCloseKey(hKey);

	}

	/**
	 * @brief Reads a string from the INI file or registry.
	 *
	 * @param[in] section       Section to look in
	 * @param[in] name          Key name of the value
	 * @param[in] default_value Value to return, if not found or if OS_reg_inited is false
	 *
	 * @returns The value of the string with the given name in the given section if found
	 *
	 * @note Copy the return value somewhere before calling os_read_string again, because it might reuse the same
	 * buffer
	 */
	static char registry_tmp_string_data[1024];
	const char * registry_read_string(const char *section, const char *name, const char *default_value)
	{
		HKEY hKey = nullptr;
		DWORD dwType, dwLen;
		char keyname[1024];
		LONG lResult;

		if (!Os_reg_inited) {
			return default_value;
		}

		HKEY useHKey = get_registry_keyname(keyname, section, Cmdline_alternate_registry_path);

		lResult = RegOpenKeyEx(useHKey,			// Where it is
			keyname,			// name of key
			0,					// DWORD reserved
			KEY_QUERY_VALUE,	// Allows all changes
			&hKey);			// Location to store key

		if (lResult != ERROR_SUCCESS) {
			goto Cleanup;
		}

		if (!name) {
			goto Cleanup;
		}

		dwLen = 1024;
		lResult = RegQueryValueEx(hKey,									// Handle to key
			name,									// The values name
			nullptr,									// DWORD reserved
			&dwType,								// What kind it is
			(ubyte *)&registry_tmp_string_data,				// value to set
			&dwLen);								// How many bytes to set

		if (lResult != ERROR_SUCCESS) {
			goto Cleanup;
		}

		default_value = registry_tmp_string_data;

	Cleanup:
		if (hKey)
			RegCloseKey(hKey);

		return default_value;
	}

	// Reads a string from the INI file.  Default_value must 
	// be passed, and if 'name' isn't found, then returns default_value
	uint registry_read_uint(const char *section, const char *name, uint default_value)
	{
		HKEY hKey = nullptr;
		DWORD dwType, dwLen;
		char keyname[1024];
		LONG lResult;
		uint tmp_val;

		if (!Os_reg_inited) {
			return default_value;
		}

		HKEY useHKey = get_registry_keyname(keyname, section, Cmdline_alternate_registry_path);

		lResult = RegOpenKeyEx(useHKey,			// Where it is
			keyname,			// name of key
			0,					// DWORD reserved
			KEY_QUERY_VALUE,	// Allows all changes
			&hKey);			// Location to store key

		if (lResult != ERROR_SUCCESS) {
			goto Cleanup;
		}

		if (!name) {
			goto Cleanup;
		}

		dwLen = 4;
		lResult = RegQueryValueEx(hKey,				// Handle to key
			name,				// The values name
			nullptr,				// DWORD reserved
			&dwType,			// What kind it is
			(ubyte *)&tmp_val,	// value to set
			&dwLen);			// How many bytes to set

		if (lResult != ERROR_SUCCESS) {
			goto Cleanup;
		}

		default_value = tmp_val;

	Cleanup:
		if (hKey)
			RegCloseKey(hKey);

		return default_value;
	}
#endif
}

#ifdef WIN32

static time_t filetime_to_timet(const FILETIME& ft)
{
	ULARGE_INTEGER ull;
	ull.LowPart = ft.dwLowDateTime;
	ull.HighPart = ft.dwHighDateTime;
	return ull.QuadPart / 10000000ULL - 11644473600ULL;
}

static std::optional<time_t> key_mod_time(bool alternate_path) {
	char keyname[1024];

	HKEY useHKey = get_registry_keyname(keyname, nullptr, alternate_path);

	HKEY hKey = nullptr;
	auto lResult = RegOpenKeyEx(useHKey,            // Where it is
								keyname,            // name of key
								0,                    // DWORD reserved
								KEY_QUERY_VALUE,    // Allows all changes
								&hKey);            // Location to store key

	if (lResult != ERROR_SUCCESS) {
		::RegCloseKey(hKey);
		if (lResult == ERROR_FILE_NOT_FOUND) {
			return std::nullopt;
		}
		return 0;
	}

	FILETIME time;
	lResult = RegQueryInfoKey(hKey,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		&time);
	::RegCloseKey(hKey);

	if (lResult != ERROR_SUCCESS) {
		return 0;
	}
	return filetime_to_timet(time);
}

std::optional<time_t> os_registry_get_last_modification_time() {

	auto standard_time = key_mod_time(false);
	auto alternate_time = key_mod_time(true);

	if (standard_time.has_value() && alternate_time.has_value()) {
		return std::max(standard_time.value(), alternate_time.value());
	} else if (alternate_time.has_value()) {
		return alternate_time.value();
	} else if (standard_time.has_value()) {
		return standard_time.value();
	} else {
		return std::nullopt;
	}
}

#endif

// ------------------------------------------------------------------------------------------------------------
// REGISTRY DEFINES/VARS
//
#ifdef SCP_UNIX
// Initialize path of old pilot files
#ifdef __APPLE__
const char* Osreg_user_dir_legacy = "Library/FS2_Open";
#else
const char* Osreg_user_dir_legacy = ".fs2_open";
#endif // __APPLE__
#endif

const char *Osreg_company_name = "Volition";
const char *Osreg_class_name = "FreeSpace2Class";

const char *Osreg_app_name = "FreeSpace2";
const char *Osreg_title = "FreeSpace 2";

const char *Osreg_config_file_name = "fs2_open.ini";
SCP_string Mod_options_file_name = "data/retail_fs2_settings.ini";

#define DEFAULT_SECTION "Default"

typedef struct KeyValue
{
	char *key;
	char *value;

	struct KeyValue *next;
} KeyValue;

typedef struct IniSection
{
	char *name;

	struct KeyValue *pairs;
	struct IniSection *next;
} IniSection;

typedef struct Profile
{
	struct IniSection *sections;
} Profile;

// For string config functions
static char tmp_string_data[1024];

// This code is needed for compatibility with the old windows registry

static char *read_line_from_file(FILE *fp)
{
	char *buf, *buf_start;
	int buflen, eol;

	buflen = 80;
	buf = (char *)vm_malloc(buflen);
	buf_start = buf;
	eol = 0;

	do {
		if (buf == nullptr) {
			return nullptr;
		}

		if (fgets(buf_start, 80, fp) == nullptr) {
			if (buf_start == buf) {
				vm_free(buf);
				return nullptr;
			}
			else {
				*buf_start = 0;
				return buf;
			}
		}

		auto len = strlen(buf_start);

		if (buf_start[len - 1] == '\n') {
			buf_start[len - 1] = 0;
			eol = 1;
		}
		else {
			buflen += 80;

			buf = (char *)vm_realloc(buf, buflen);

			/* be sure to skip over the proper amount of nulls */
			buf_start = buf + (buflen - 80) - (buflen / 80) + 1;
		}
	} while (!eol);

	return buf;
}

static char *trim_string(char *str)
{
	char *ptr;

	if (str == nullptr)
		return nullptr;

	/* kill any comment */
	ptr = strchr(str, ';');
	if (ptr)
		*ptr = 0;
	ptr = strchr(str, '#');
	if (ptr)
		*ptr = 0;

	ptr = str;
	auto len = strlen(str);
	if (len > 0) {
		ptr += len - 1;
	}

	while ((ptr > str) && isspace(*ptr)) {
		ptr--;
	}

	if (*ptr) {
		ptr++;
		*ptr = 0;
	}

	ptr = str;
	while (*ptr && isspace(*ptr)) {
		ptr++;
	}

	return ptr;
}

static Profile *profile_read(const char *file)
{
	FILE *fp = nullptr;
	char *str;

	if (os_is_legacy_mode()) {
#ifdef WIN32
		return nullptr; // No config file in legacy mode
#else
		// Try to use the config file at the old location
		char legacy_path[MAX_PATH_LEN];
		snprintf(legacy_path, MAX_PATH_LEN, "%s/%s/%s", getenv("HOME"), Osreg_user_dir_legacy, file);

		fp = fopen(legacy_path, "rt");
#endif
	}
	else {
		fp = fopen(os_get_config_path(file).c_str(), "rt");
	}

	if (fp == nullptr)
		return nullptr;

	// Defaults aren't a safe fallback here, since the next settings save would overwrite the file
	char probe[4];
	auto probe_len = fread(probe, 1, sizeof(probe), fp);
	auto encoding = util::guess_encoding(probe, probe_len, false);
	if (encoding != util::Encoding::ASCII && encoding != util::Encoding::UTF8)
		Error(LOCATION, "%s is in an Unicode/UTF format that cannot be read by FreeSpace Open. Please convert it to UTF-8\n", file);

	// some editors save a UTF-8 byte order mark, which would hide the first section header
	fseek(fp, static_cast<long>(util::bom_length(probe, probe_len)), SEEK_SET);

	Profile *profile = (Profile *)vm_malloc(sizeof(Profile));
	profile->sections = nullptr;

	IniSection **sp_ptr = &(profile->sections);
	IniSection *sp = nullptr;

	KeyValue **kvp_ptr = nullptr;

	while ((str = read_line_from_file(fp)) != nullptr) {
		char *ptr = trim_string(str);

		if (*ptr == '[') {
			ptr++;

			char *pend = strchr(ptr, ']');
			if (pend != nullptr) {
				// if (pend[1]) { /* trailing garbage! */ }

				*pend = 0;

				if (*ptr) {
					sp = (IniSection *)vm_malloc(sizeof(IniSection));
					sp->next = nullptr;

					sp->name = vm_strdup(ptr);
					sp->pairs = nullptr;

					*sp_ptr = sp;
					sp_ptr = &(sp->next);

					kvp_ptr = &(sp->pairs);
				} // else { /* null name! */ }
			} // else { /* incomplete section name! */ }
		}
		else {
			if (*ptr) {
				char *key = ptr;
				char *value = nullptr;

				ptr = strchr(ptr, '=');
				if (ptr != nullptr) {
					*ptr = 0;
					ptr++;

					value = ptr;
				} // else { /* random garbage! */ }

				if (key && *key && value /* && *value */) {
					if (sp != nullptr) {
						KeyValue *kvp = (KeyValue *)vm_malloc(sizeof(KeyValue));

						kvp->key = vm_strdup(key);
						kvp->value = vm_strdup(value);

						kvp->next = nullptr;

						*kvp_ptr = kvp;
						kvp_ptr = &(kvp->next);
					} // else { /* key/value with no section! */
				} // else { /* malformed key/value entry! */ }
			} // else it's just a comment or empty string
		}

		vm_free(str);
	}

	fclose(fp);

	return profile;
}

static void profile_free(Profile *profile)
{
	if (profile == nullptr)
		return;

	IniSection *sp = profile->sections;
	while (sp != nullptr) {
		IniSection *st = sp;
		KeyValue *kvp = sp->pairs;

		while (kvp != nullptr) {
			KeyValue *kvt = kvp;

			vm_free(kvp->key);
			vm_free(kvp->value);

			kvp = kvp->next;
			vm_free(kvt);
		}

		vm_free(sp->name);

		sp = sp->next;
		vm_free(st);
	}

	vm_free(profile);
}

static Profile *profile_update(Profile *profile, const char *section, const char *key, const char *value)
{
	if (profile == nullptr) {
		/* nothing to delete */
		if (value == nullptr)
			return nullptr;

		profile = (Profile *)vm_malloc(sizeof(Profile));

		profile->sections = nullptr;
	}

	KeyValue *kvp;

	IniSection **sp_ptr = &(profile->sections);
	IniSection *sp = profile->sections;

	while (sp != nullptr) {
		if (strcmp(section, sp->name) == 0) {
			KeyValue **kvp_ptr = &(sp->pairs);
			kvp = sp->pairs;

			while (kvp != nullptr) {
				if (strcmp(key, kvp->key) == 0) {
					vm_free(kvp->value);

					if (value == nullptr) {
						*kvp_ptr = kvp->next;

						vm_free(kvp->key);
						vm_free(kvp);
					}
					else {
						kvp->value = vm_strdup(value);
					}

					/* all done */
					return profile;
				}

				kvp_ptr = &(kvp->next);
				kvp = kvp->next;
			}

			if (value != nullptr) {
				/* key not found */
				kvp = (KeyValue *)vm_malloc(sizeof(KeyValue));
				kvp->next = nullptr;
				kvp->key = vm_strdup(key);
				kvp->value = vm_strdup(value);
			}

			*kvp_ptr = kvp;

			/* all done */
			return profile;
		}

		sp_ptr = &(sp->next);
		sp = sp->next;
	}

	/* section not found */

	// a null value means delete, so there is nothing to do; vm_strdup(nullptr) below would crash
	if (value == nullptr)
		return profile;

	sp = (IniSection *)vm_malloc(sizeof(IniSection));
	sp->next = nullptr;
	sp->name = vm_strdup(section);

	kvp = (KeyValue *)vm_malloc(sizeof(KeyValue));
	kvp->next = nullptr;
	kvp->key = vm_strdup(key);
	kvp->value = vm_strdup(value);

	sp->pairs = kvp;

	*sp_ptr = sp;

	return profile;
}

static char *profile_get_value(Profile *profile, const char *section, const char *key)
{
	if (profile == nullptr)
		return nullptr;

	IniSection *sp = profile->sections;

	while (sp != nullptr) {
		if (stricmp(section, sp->name) == 0) {
			KeyValue *kvp = sp->pairs;

			while (kvp != nullptr) {
				if (strcmp(key, kvp->key) == 0) {
					return kvp->value;
				}
				kvp = kvp->next;
			}
		}

		sp = sp->next;
	}

	/* not found */
	return nullptr;
}

static void profile_save(Profile *profile, const char *file)
{
	FILE *fp = nullptr;
	char tmp[MAX_PATH] = "";
	char tmp2[MAX_PATH] = "";

	if (profile == nullptr)
		return;

	fp = fopen(os_get_config_path(file).c_str(), "wt");

	if (fp == nullptr)
		return;

	IniSection *sp = profile->sections;

	while (sp != nullptr) {
		sprintf(tmp, NOX("[%s]\n"), sp->name);
		fputs(tmp, fp);

		KeyValue *kvp = sp->pairs;
		while (kvp != nullptr) {
			sprintf(tmp2, NOX("%s=%s\n"), kvp->key, kvp->value);
			fputs(tmp2, fp);
			kvp = kvp->next;
		}

		fprintf(fp, "\n");

		sp = sp->next;
	}

	fclose(fp);
}

// os registry functions -------------------------------------------------------------

static Profile* Osreg_profile = nullptr;
static Profile* Mod_settings_profile = nullptr;

static bool mod_settings_file_can_be_opened(const SCP_string& path)
{
	if (Cmdline_get_options) {
		// a query must not create the file (a missing one makes the first launch inherit fs2_open.ini), so it asks
		// what the append below would find: a file that opens for writing, or a folder to create one in
		FILE* fp = fopen(path.c_str(), "r+");
		if (fp != nullptr) {
			fclose(fp);
			return true;
		}
		SDL_PathInfo info;
		if (SDL_GetPathInfo(path.c_str(), &info)) {
			return false;
		}
		const auto folder = path.substr(0, path.find_last_of(DIR_SEPARATOR_CHAR));
		if (!SDL_GetPathInfo(folder.c_str(), &info) || info.type != SDL_PATHTYPE_DIRECTORY) {
			return false;
		}
#ifdef SCP_UNIX
		return access(folder.c_str(), W_OK | X_OK) == 0;
#else
		return true;
#endif
	}
	FILE* fp = fopen(path.c_str(), "a");
	if (fp == nullptr) {
		return false;
	}
	fclose(fp);
	return true;
}

// initialize the registry. setup default keys to use
void os_init_registry_stuff(const char* company, const char* app)
{
	if (company) {
		strcpy_s(szCompanyName, company);
	} else {
		strcpy_s(szCompanyName, Osreg_company_name);
	}

	if (app) {
		strcpy_s(szAppName, app);
	} else {
		strcpy_s(szAppName, Osreg_app_name);
	}

	Osreg_profile = profile_read(Osreg_config_file_name);

	// Handle mod specific settings and in-game options through a mod specific file
	// This gets the mod file using the mod cmdline string, stripping Launcher version data
	// so that mod settings are mod-version agnostic but still specific to a unique mod.
	if (Cmdline_mod != nullptr) {
		SCP_string str = Cmdline_mod;
		// Trim any trailing folders so we get just the name of the root mod folder
		str = str.substr(0, str.find_first_of(DIR_SEPARATOR_CHAR));
		
		// Now trim off any Knossos versioning details so that settings are not mod version specific
		// This is a little silly because Knossos and KNet sometimes append other stuff to the mod folder
		// like "-DevEnv". So what we do here is go section by section across the string using "-" as a
		// delimiter. If that section is not the semantic version for the mod we discard it. Once we find
		// the semantic version, we know we're done. Drop the version and we have the full mod folder string.
		// This allows for mods that have a "-" in the folder string while also handling any number of trailing
		// data sections.
		auto isSemanticVersion = [](const SCP_string& input) {
			int dotCount = 0;
			bool isNumeric = true;

			for (char c : input) {
				if (c == '.') {
					dotCount++;
				} else if (!(c >= '0' && c <= '9')) {
					isNumeric = false;
					break;
				}
			}

			// I don't think true Semantic versioning allows for additional dots
			// and anything after a dash would be handled in a previous run of this lambda
			// but in our limited use-case here, allowing for 2 or more dots is probably fine.
			// The point is to find the version so we have a reference point in the string
			// so the exact format isn't super important here.
			return (dotCount >= 2 && isNumeric);
		};

		auto getLastSection = [](const SCP_string& input)
		{
			// Find the position of the last dash in the string
			size_t pos = input.rfind('-');
			// Extract the substring before the last dash (if found)
			SCP_string result = (pos != SCP_string::npos) ? input.substr(pos + 1) : input;

			return result;
		};

		int count = 0;

		// The count is used here as a limiter. If we don't find the semantic version after a
		// few tries then we are probably running the game outside of the Knossos/KNet environment. 
		// So after that we should give up and go with the string we have.
		while (!isSemanticVersion(getLastSection(str)) && (count <= 4)) {
			size_t dashPos = str.rfind("-");
			str = (dashPos != std::string::npos) ? str.substr(0, dashPos) : str;
			count++;
		}

		// Now we know we have just the mod root and the version. So drop the version and we're done!
		size_t pos = str.rfind("-");
		str = (pos != std::string::npos) ? str.substr(0, pos) : str;

		// Make sure we have a usable string
		if (str.length() > 0) {
			// Append "_settings.ini" and use the data/ directory
			Mod_options_file_name = "data/" + str + "_settings.ini";

			// Test if the new save file exists
			FILE* file = fopen(os_get_config_path(Mod_options_file_name).c_str(), "r");
			if (file != nullptr) {
				fclose(file);
			} else {
				Ingame_options_save_found = false;
			}
		} else {
			// If we can't find the mod specific string then fallback to the fs2_open ini
			// We don't set Ingame_options_save_found to false here because if we do that
			// then we are assuming we have a proper save file to use later during runtime,
			// but in this case we do not.
			Mod_options_file_name = Osreg_config_file_name;
		}
	}

	mprintf(("Setting local mod settings ini file to '%s'\n", Mod_options_file_name.c_str()));

	// If the mod settings file doesn't exist create it if it doesn't so that the
	// Mod_options_profile can be written to later during runtime.
	if (!mod_settings_file_can_be_opened(os_get_config_path(Mod_options_file_name))) {
		Ingame_options_save_found = false;
	}

	// Load the mod settings profile if we have one, otherwise pull the settings from the
	// fs2_open.ini to start with.
	if (Ingame_options_save_found) {
		Mod_settings_profile = profile_read(Mod_options_file_name.c_str());
	} else {
		Mod_settings_profile = profile_read(Osreg_config_file_name);
	}

	Os_reg_inited = 1;
}

static bool path_is_absolute(const SCP_string& path)
{
#ifdef WIN32
	// a root-relative or drive-relative path is already tied to a drive, so joining it to the working folder breaks it
	const bool drive = path.size() >= 2 && path[1] == ':';
	return drive || (!path.empty() && (path[0] == '\\' || path[0] == '/'));
#else
	return !path.empty() && path[0] == '/';
#endif
}

SCP_string os_get_mod_settings_path()
{
	auto path = os_get_config_path(Mod_options_file_name);
	// portable mode, legacy Windows and a relative FSO_PREFERENCES_PATH give a path from the game folder, which a
	// launcher may not be working in
	if (!path_is_absolute(path)) {
		char* cwd = SDL_GetCurrentDirectory();
		if (cwd != nullptr) {
			const bool dot = path.compare(0, 2, "." DIR_SEPARATOR_STR) == 0;
			path = SCP_string(cwd) + (dot ? path.substr(2) : path);
			SDL_free(cwd);
		}
	}
	return path;
}

bool os_mod_settings_inherited()
{
	return !Ingame_options_save_found && Mod_options_file_name != Osreg_config_file_name;
}

void os_deinit_registry_stuff()
{
	if (Osreg_profile != nullptr) {
		profile_free(Osreg_profile);
		Osreg_profile = nullptr;
	}

	if (Mod_settings_profile != nullptr) {
		profile_free(Mod_settings_profile);
		Mod_settings_profile = nullptr;
	}
}
bool os_config_has_value(const char* section, const char* name, bool use_mod_file)
{
#ifdef WIN32
	if (!use_mod_file && Osreg_profile == nullptr) {
		// No config file, fall back to registy
		return registry_read_string(section, name, nullptr) != nullptr;
	}
#endif
	Profile* profile = Osreg_profile;
	if (use_mod_file) {
		profile = Mod_settings_profile;
	}

	if (section == nullptr)
		section = DEFAULT_SECTION;

	char* ptr = profile_get_value(profile, section, name);

	return ptr != nullptr;
}

const char* os_config_read_string(const char* section, const char* name, const char* default_value, bool use_mod_file)
{
#ifdef WIN32
	if (!use_mod_file && Osreg_profile == nullptr) {
		// No config file, fall back to registy
		return registry_read_string(section, name, default_value);
	}
#endif
	Profile* profile = Osreg_profile;
	if (use_mod_file) {
		profile = Mod_settings_profile;
	}

	nprintf(("Registry", "os_config_read_string(): section = \"%s\", name = \"%s\", default value: \"%s\"\n",
		(section) ? section : DEFAULT_SECTION, name, (default_value) ? default_value : NOX("NULL")));

	if (section == nullptr)
		section = DEFAULT_SECTION;

	char* ptr = profile_get_value(profile, section, name);

	if (ptr != nullptr) {
		SCP_truncate_copy(tmp_string_data, ptr);
		default_value = tmp_string_data;
	}

	return default_value;
}

unsigned int os_config_read_uint(const char* section, const char* name, unsigned int default_value, bool use_mod_file)
{
#ifdef WIN32
	if (!use_mod_file && Osreg_profile == nullptr) {
		// No config file, fall back to registy
		return registry_read_uint(section, name, default_value);
	}
#endif
	Profile* profile = Osreg_profile;
	if (use_mod_file) {
		profile = Mod_settings_profile;
	}

	if (section == nullptr)
		section = DEFAULT_SECTION;

	char* ptr = profile_get_value(profile, section, name);

	if (ptr != nullptr) {
		default_value = atoi(ptr);
	}

	return default_value;
}

void os_config_write_string(const char* section, const char* name, const char* value, bool use_mod_file)
{
#ifdef WIN32
	// When there is no config file then it shouldn't be created because that would "hide" all previous settings
	// Instead fall back to writing the settings to the config file
	if (!use_mod_file && Osreg_profile == nullptr) {
		registry_write_string(section, name, value);
		return;
	}
#endif
	Profile** profile = &Osreg_profile;
	const char* file = Osreg_config_file_name;
	if (use_mod_file) {
		profile = &Mod_settings_profile;
		file = Mod_options_file_name.c_str();
	}

	if (section == nullptr)
		section = DEFAULT_SECTION;

	*profile = profile_update(*profile, section, name, value);
	profile_save(*profile, file);
}

void os_config_write_uint(const char* section, const char* name, unsigned int value, bool use_mod_file)
{
#ifdef WIN32
	// When there is no config file then it shouldn't be created because that would "hide" all previous settings
	// Instead fall back to writing the settings to the config file
	if (!use_mod_file && Osreg_profile == nullptr) {
		registry_write_uint(section, name, value);
		return;
	}
#endif
	Profile** profile = &Osreg_profile;
	const char* file = Osreg_config_file_name;
	if (use_mod_file) {
		profile = &Mod_settings_profile;
		file = Mod_options_file_name.c_str();
	}

	if (section == nullptr)
		section = DEFAULT_SECTION;

	char buf[21];

	snprintf(buf, 21, "%u", value);

	*profile = profile_update(*profile, section, name, buf);
	profile_save(*profile, file);
}

