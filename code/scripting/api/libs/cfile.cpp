//
//

#include "cfile.h"
#include "cfile/cfile.h"
#include "cfile/cfilesystem.h"
#include "scripting/api/objs/file.h"
#include "scripting/lua/LuaTable.h"

namespace scripting {
namespace api {

//**********LIBRARY: CFILE
//WMC - It's on my to-do list! (Well, if I had one anyway)
//WMC - Did it. I had to invent a to-do list first, though.
//Ironically, I never actually put this on it.
ADE_LIB(l_CFile, "CFile", "cf", "CFile FS2 filesystem access");

bool script_filename_allowed(const char* filename, bool only_reading)
{
	const SCP_string name = filename;
	const auto first_slash = name.find_first_of("/\\");

	// a drive letter, as in "C:", also makes it a full path
	bool allowed = name.find(':') != 1 && (only_reading ? first_slash != 0 : first_slash == SCP_string::npos);

	for (size_t start = 0; allowed && start <= name.size();) {
		const auto end = std::min(name.find_first_of("/\\", start), name.size());
		const auto part = name.substr(start, end - start);

		// Windows ignores spaces and dots at the end of a name, so ".. " can also mean the parent folder
		allowed = part.find_first_not_of(". ") != SCP_string::npos || std::count(part.begin(), part.end(), '.') < 2;
		start = end + 1;
	}

	if (!allowed) {
		mprintf(("A script tried to use a file name that isn't allowed: '%s'\n", filename));
	}

	return allowed;
}

// The root folder can be the one that the game's program files are in, and data (but not its subfolders) can be where the
// game looks for its command line at the next start. So scripts can only change plain data files in these two.
static bool script_can_change_file(const char* filename, int path)
{
	const auto extension = strrchr(filename, '.');
	const bool is_data = extension != nullptr && (!stricmp(extension, ".json") || !stricmp(extension, ".txt"));

	// the launcher keeps these in a mod's folder, and they decide how the game is started
	const bool is_launcher_file = !stricmp(filename, "mod.json") || !stricmp(filename, "mod_settings.json");

	// on Windows, "a.dll:b.txt" is a part of a.dll
	if ((path != CF_TYPE_ROOT && path != CF_TYPE_DATA) || (is_data && !is_launcher_file && strchr(filename, ':') == nullptr)) {
		return true;
	}

	mprintf(("A script can't change this file in the root or data folder: '%s'\n", filename));
	return false;
}

ADE_FUNC(deleteFile, l_CFile, "string Filename, string Path", "Deletes given file. Path must be specified. Use a slash for the root directory. In the root and data directories, only the files that openFile can write there can be deleted. The filename can't contain slashes.", "boolean", "True if deleted, false")
{
	const char* n_filename = nullptr;
	const char *n_path = "";
	if(!ade_get_args(L, "ss", &n_filename, &n_path))
		return ade_set_error(L, "b", false);

	if(!script_filename_allowed(n_filename, false))
		return ade_set_error(L, "b", false);

	int path = CF_TYPE_INVALID;
	if(n_path != NULL && strlen(n_path))
		path = cfile_get_path_type(n_path);

	if(path == CF_TYPE_INVALID || !script_can_change_file(n_filename, path))
		return ade_set_error(L, "b", false);

	return ade_set_args(L, "b", cf_delete(n_filename, path) != 0);
}

ADE_FUNC(fileExists, l_CFile, "string Filename, [string Path = \"\", boolean CheckVPs = false]", "Checks if a file exists. Use a blank string for path for any directory, or a slash for the root directory. The filename can't be a full path or contain \"..\".", "boolean", "True if file exists, false or nil otherwise")
{
	const char* n_filename = nullptr;
	const char *n_path = "";
	bool check_vps = false;
	if(!ade_get_args(L, "s|sb", &n_filename, &n_path, &check_vps))
		return ADE_RETURN_NIL;

	if(!script_filename_allowed(n_filename, true))
		return ade_set_error(L, "b", false);

	int path = CF_TYPE_ANY;
	if(n_path != NULL && strlen(n_path))
		path = cfile_get_path_type(n_path);

	if(path == CF_TYPE_INVALID)
		return ade_set_error(L, "b", false);

	if(!check_vps)
		return ade_set_args(L, "b", cf_exists(n_filename, path) != 0);
	else
		return ade_set_args(L, "b", cf_exists_full(n_filename, path ) != 0);
}

ADE_FUNC(listFiles, l_CFile, "string directory, string filter",
         "Lists all the files in the specified directory matching a filter. The filter must have the format "
         "\"*<rest>\" (the wildcard has to appear at the start), \"<subfolder>/*<rest>\" (to check subfolder(s)) "
         "or \"*/*<rest>\" (for a glob search). It can't be a full path or contain \"..\".",
         "table", "A table with all matching files or nil on error")
{
	using namespace luacpp;

	const char* dir = nullptr;
	const char* filter = nullptr;
	if (!ade_get_args(L, "ss", &dir, &filter)) {
		return ADE_RETURN_NIL;
	}

	if (!script_filename_allowed(filter, true)) {
		return ADE_RETURN_NIL;
	}

	SCP_string filter_str = filter;
	if (filter_str.empty()) {
		LuaError(L, "The filter \"%s\" is not valid! It may not be empty.", filter);
		return ADE_RETURN_NIL;
	}

	// allow subpath in filter, but it can't be the first part of the filter
	bool has_subpath = ((filter_str.find("/*") % SCP_string::npos) > 0);
	if ((filter_str[0] != '*') && !has_subpath) {
		LuaError(L, "The filter \"%s\" is not valid! The first character must be a '*', or it must follow a path.", filter);
		return ADE_RETURN_NIL;
	}

	SCP_string ext; // Extension with '.' if it exists
	auto dot_pos = filter_str.find('.');
	if (dot_pos != SCP_string::npos) {
		ext = filter_str.substr(dot_pos);
	}

	auto path_type = cfile_get_path_type(dir);
	if (path_type == CF_TYPE_INVALID) {
		LuaError(L, "The directory \"%s\" is not valid!", dir);
		return ADE_RETURN_NIL;
	}

	SCP_vector<SCP_string> files;
	cf_get_file_list(files, path_type, filter, CF_SORT_NAME);

	LuaTable table = LuaTable::create(L);
	for (size_t i = 0; i < files.size(); ++i) {
		// Add the extension since cf_get_file_list removes it. We use the filter without the preceeding '*' here
		table.addValue(i + 1, files[i] + ext);
	}

	return ade_set_args(L, "t", &table);
}

ADE_FUNC(openFile, l_CFile, "string Filename, [string Mode=\"r\", string Path = \"\"]",
		 "Opens a file. 'Mode' uses standard C fopen arguments. In read mode use a blank string for path for any directory, "
			"or a slash for the root directory. When using write mode a valid path must be specified. "
			"The filename can have subfolders in read mode, but it can't be a full path or contain \"..\". In write mode it can't contain slashes, "
			"and only .json and .txt files can be written directly in the root and data directories, except the launcher's mod.json and mod_settings.json. "
			"Be EXTREMELY CAREFUL when using this function, as you may PERMANENTLY delete any file by accident",
		 "file",
		 "File handle, or invalid file handle if the specified file couldn't be opened")
{
	const char* n_filename = nullptr;
	const char *n_mode = "r";
	const char *n_path = "";
	if(!ade_get_args(L, "s|ss", &n_filename, &n_mode, &n_path))
		return ade_set_error(L, "o", l_File.Set(cfile_h()));

	const bool only_reading = strpbrk(n_mode, "wa+") == nullptr;
	if(!script_filename_allowed(n_filename, only_reading))
		return ade_set_error(L, "o", l_File.Set(cfile_h()));

	int path = CF_TYPE_ANY;
	if(n_path != NULL && strlen(n_path))
		path = cfile_get_path_type(n_path);

	if(path == CF_TYPE_INVALID)
		return ade_set_error(L, "o", l_File.Set(cfile_h()));

	if(!only_reading && (path == CF_TYPE_ANY || !script_can_change_file(n_filename, path)))
		return ade_set_error(L, "o", l_File.Set(cfile_h()));

	CFILE *cfp = cfopen(n_filename, n_mode, path);

	if(!cf_is_valid(cfp))
		return ade_set_error(L, "o", l_File.Set(cfile_h()));

	return ade_set_args(L, "o", l_File.Set(cfile_h(cfp)));
}

ADE_FUNC(openTempFile, l_CFile, NULL, "Opens a temp file that is automatically deleted when closed", "file", "File handle, or invalid file handle if tempfile couldn't be created")
{
	return ade_set_args(L, "o", l_File.Set(cfile_h(ctmpfile())));
}

ADE_FUNC(renameFile, l_CFile, "string CurrentFilename, string NewFilename, string Path", "Renames given file. Path must be specified. Use a slash for the root directory. In the root and data directories, both names have to be ones that openFile can write there. The filenames can't contain slashes.", "boolean", "True if file was renamed, otherwise false")
{
	const char* n_filename     = nullptr;
	const char* n_new_filename = nullptr;
	const char *n_path = "";
	if(!ade_get_args(L, "ss|s", &n_filename, &n_new_filename, &n_path))
		return ade_set_error(L, "b", false);

	if(!script_filename_allowed(n_filename, false) || !script_filename_allowed(n_new_filename, false))
		return ade_set_error(L, "b", false);

	int path = CF_TYPE_INVALID;
	if(n_path != NULL && strlen(n_path))
		path = cfile_get_path_type(n_path);

	if(path == CF_TYPE_INVALID || !script_can_change_file(n_filename, path) || !script_can_change_file(n_new_filename, path))
		return ade_set_error(L, "b", false);

	return ade_set_args(L, "b", cf_rename(n_filename, n_new_filename, path) == CF_RENAME_SUCCESS);
}

}
}

