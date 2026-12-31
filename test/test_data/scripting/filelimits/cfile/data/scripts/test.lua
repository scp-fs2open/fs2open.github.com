-- "../scripts/assert.lua" and the files under "scripting" are really there, so only the name check can refuse them
local dir = "data/scripts"

local function is_open(name, mode, folder)
	local file = cf.openFile(name, mode, folder or dir)
	local valid = file:isValid()
	if valid then
		file:close()
	end
	return valid
end

assert(is_open("test.lua", "r"), "a plain name should be readable")
assert(is_open("sub/lib.lua", "r"), "a name with a subfolder should be readable")
assert(require("sub.lib") == "a module in a subfolder", "require should find modules in subfolders")

-- "r+" and "a" don't change the file
for _, mode in ipairs({"r+", "a"}) do
	assert(not is_open("scripting/data/scripts/assert.lua", mode), "a name with a slash should not be opened with mode " .. mode)
end

assert(cf.fileExists("test.lua", dir), "a plain name should exist")
assert(not cf.fileExists("../scripts/assert.lua", dir), "a name with .. should not be looked up")
assert(#cf.listFiles(dir, "sub/*.lua") == 1, "a filter with a subfolder should work")
assert(cf.listFiles(dir, "../scripts/*.lua") == nil, "a filter with .. should not work")

-- in case an earlier run left them behind
cf.deleteFile("fso_limits.txt", dir)
cf.deleteFile("fso_renamed.txt", dir)

assert(is_open("fso_limits.txt", "w"), "a plain name should be writable")
assert(not cf.deleteFile("../scripts/fso_limits.txt", dir), "a name with .. should not be deleted")
assert(not cf.renameFile("../scripts/fso_limits.txt", "fso_renamed.txt", dir), "a name with .. should not be renamed")
assert(not cf.renameFile("fso_limits.txt", "../scripts/fso_renamed.txt", dir), "a name with .. should not be a new name")
assert(cf.renameFile("fso_limits.txt", "fso_renamed.txt", dir), "a plain name should be renamed")
assert(cf.deleteFile("fso_renamed.txt", dir), "a plain name should be deleted")

-- in the root folder, only .json and .txt files can be changed, in upper or lower case
cf.deleteFile("fso_limits.JSON", "/")
cf.deleteFile("fso_renamed.TXT", "/")

for _, name in ipairs({"fso_limits.dll", "fso_limits.json.exe", "fso_limits.txt.", "fso_limits", "fso_limits.dll:a.txt", "mod.json", "Mod_Settings.json"}) do
	assert(not is_open(name, "w", "/"), name .. " should not be writable in the root folder")
end

assert(is_open("fso_limits.JSON", "w", "/"), "a .json file should be writable in the root folder")
assert(not cf.renameFile("fso_limits.JSON", "fso_limits.dll", "/"), "a file should not be renamed to another kind in the root folder")
assert(cf.renameFile("fso_limits.JSON", "fso_renamed.TXT", "/"), "a .json file should be renamed in the root folder")
assert(cf.deleteFile("fso_renamed.TXT", "/"), "a .txt file should be deleted in the root folder")

-- the same goes for data itself, where cmdline_fso.cfg has the game's command line
cf.deleteFile("fso_limits.txt", "data")

for _, name in ipairs({"cmdline_fso.cfg", "cmdline_fso.cfg.", "CMDLIN~1.CFG", "fso_limits.dll"}) do
	assert(not is_open(name, "w", "data"), name .. " should not be writable in data")
	assert(not is_open(name, "a", "data/"), name .. " should not be writable in data/")
end

assert(is_open("fso_limits.txt", "w", "data"), "a .txt file should be writable in data")
assert(not cf.renameFile("fso_limits.txt", "cmdline_fso.cfg", "data"), "a file should not be renamed to another kind in data")
assert(cf.deleteFile("fso_limits.txt", "data"), "a .txt file should be deleted in data")

-- other folders, also those in data, take any kind of file
assert(is_open("fso_limits.dat", "w"), "another kind of file should be writable in a data folder")
assert(cf.deleteFile("fso_limits.dat", dir), "another kind of file should be deleted in a data folder")
