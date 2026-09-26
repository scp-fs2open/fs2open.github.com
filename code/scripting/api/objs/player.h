#pragma once

#include "playerman/player.h"
#include "scripting/ade_api.h"

#include <memory>

namespace scripting::api
{

class player_h
{
	std::shared_ptr<player> _plr;
  public:
	player_h();
	player_h(player* plr);
	player_h(const player& plr);

	bool isValid() const;

	player* get();
	const std::shared_ptr<player>& getShared() const;
};

DECLARE_ADE_OBJ(l_Player, player_h);

// Refers to a player's live stats.  Shares ownership of an owned player (e.g. from ba.loadPlayer) so it can outlive the player handle.
class scoring_stats_h
{
	std::shared_ptr<player> _plr;
  public:
	scoring_stats_h();
	explicit scoring_stats_h(std::shared_ptr<player> plr);

	// for players in static storage, such as Players[]
	static scoring_stats_h nonOwning(player* plr);

	bool isValid() const;

	scoring_struct* get();
	player* getPlayer();
};

DECLARE_ADE_OBJ(l_ScoringStats, scoring_stats_h);

// True in multiplayer, where Lua may not change scoring data (stats or ship damage records) because only the server's copy is authoritative
bool scoring_setter_blocked();

}
