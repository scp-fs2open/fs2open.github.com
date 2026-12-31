-- what scripts can reach of Lua's own libraries
local io = require("io")
local os = require("os")

for _, name in ipairs({"input", "output", "lines", "popen"}) do
	assert(io[name] == nil, "io." .. name .. " should not be available")
end
for _, name in ipairs({"execute", "remove", "rename"}) do
	assert(os[name] == nil, "os." .. name .. " should not be available")
end

-- this file is really there
assert(io.open("scripting/data/scripts/assert.lua", "r") == nil, "io.open should not open files")

assert(loadfile == nil, "loadfile should not be available")
assert(dofile == nil, "dofile should not be available")
assert(loadlib == nil, "loadlib should not be available")
assert(package.loadlib == nil, "package.loadlib should not be available")

-- LuaJIT adds ffi again when it reads a 64-bit number, unless it was loaded before
loadstring("return 1LL")
for _, name in ipairs({"ffi", "string.buffer"}) do
	assert(package.loaded[name] == nil and not pcall(require, name), "LuaJIT's " .. name .. " module should not be available")
end

-- modules that are already there, and the game's own loader from cfile_require.lua
assert(#package.loaders == 2, "unexpected number of module loaders: " .. #package.loaders)
package.preload.file_limits_module = function() return "preloaded" end
assert(require("file_limits_module") == "preloaded", "require should find preloaded modules")
