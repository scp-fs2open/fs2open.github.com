-- In multiplayer, the scoring setters change nothing (and raise no error).  Each setter
-- has to check for this itself, so every Mission* virtual variable is tried.

local attempts = {
	number = function(value) return value + 7 end,
	boolean = function(value) return not value end,
	string = function() return "Test Medal" end,
}

local stats = ba.getCurrentPlayer().Stats
local virtvars = getmetatable(stats).__virtvars

-- SaveLoadX (in fso-scripts) looks here to detect the scoring API
assert(virtvars.MissionAllKills, "MissionAllKills should be listed in the metatable")

for name in pairs(virtvars) do
	if name:find("^Mission") then
		local before = stats[name]
		local attempt = attempts[type(before)]
		assert(attempt, name .. " has a type this test does not know how to change")

		stats[name] = attempt(before)
		assert(stats[name] == before, name .. " should not change in multiplayer")
	end
end
