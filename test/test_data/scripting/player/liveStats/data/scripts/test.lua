-- A scoring_stats handle refers to the player's live stats, so a handle fetched
-- before a write sees it.

local stats = ba.getCurrentPlayer().Stats
local earlier = ba.getCurrentPlayer().Stats

stats.MissionTotalKills = 42
assert(earlier.MissionTotalKills == 42, "an earlier handle should see a later write")
