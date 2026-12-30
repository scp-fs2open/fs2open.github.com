#pragma once

#include "scripting/ade_api.h"

namespace scripting {
namespace api {

DECLARE_ADE_LIB(l_CFile);

/**
 * @brief Checks a file name from a script, so that scripts only reach files in the game's folders
 *
 * To read a file, the name can have subfolders, but it can't be a full path or contain "..". To write, delete or rename
 * one, it has to be a plain name, since the folder is a separate argument. Both kinds of slash count on every system.
 *
 * @param filename The name the script passed in
 * @param only_reading @c true if the file is only going to be read
 * @return @c true if the name can be used, @c false (and a line in a debug build's log) if not
 */
bool script_filename_allowed(const char* filename, bool only_reading);

}
}


