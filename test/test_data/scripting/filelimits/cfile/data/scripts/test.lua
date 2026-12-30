-- "../scripts/assert.lua" and the files under "scripting" are really there, so only the name check can refuse them
local dir = "data/scripts"

local function is_open(name, mode)
	local file = cf.openFile(name, mode, dir)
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
