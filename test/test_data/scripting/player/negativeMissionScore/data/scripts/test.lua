-- Friendly kills subtract from the score, so unlike the counters it does not clamp at 0.

local stats = ba.getCurrentPlayer().Stats

stats.MissionScore = -200
assert(stats.MissionScore == -200, "MissionScore should keep a negative value")
