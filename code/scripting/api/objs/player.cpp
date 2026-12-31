//
//

#include "player.h"

#include "gamesequence/gamesequence.h"
#include "menuui/mainhallmenu.h"
#include "menuui/readyroom.h"
#include "menuui/techmenu.h"
#include "mission/missioncampaign.h"
#include "pilotfile/pilotfile.h"
#include "playerman/player.h"
#include "stats/medals.h"
#include "scripting/api/objs/rank.h"
#include "scripting/api/objs/shipclass.h"
#include "scripting/lua/LuaTable.h"
#include "ship/ship.h"
#include "freespace.h"

namespace scripting::api
{

static std::shared_ptr<player> non_owning_player(player* plr)
{
	return {plr, [](player*) {}};
}

player_h::player_h() = default;
player_h::player_h(player* plr)
	: _plr(plr != nullptr ? non_owning_player(plr) : nullptr)
{}
player_h::player_h(const player& plr)
	: _plr(std::make_shared<player>())
{
	_plr->assign(&plr);
}
bool player_h::isValid() const { return _plr != nullptr; }
player* player_h::get() { return _plr.get(); }
const std::shared_ptr<player>& player_h::getShared() const { return _plr; }

//**********HANDLE: Player
ADE_OBJ(l_Player, player_h, "player", "Player handle");


ADE_VIRTVAR(Stats, l_Player, "scoring_stats stats", "The scoring stats of this player.  The handle refers to the player's live stats, not a copy.", "scoring_stats", "The player stats or invalid handle")
{
	player_h* plr = nullptr;
	if (!ade_get_args(L, "o", l_Player.GetPtr(&plr)))
		return ade_set_error(L, "o", l_ScoringStats.Set(scoring_stats_h()));

	if (!plr->isValid())
		return ade_set_error(L, "o", l_ScoringStats.Set(scoring_stats_h()));

	return ade_set_args(L, "o", l_ScoringStats.Set(scoring_stats_h(plr->getShared())));
}

ADE_VIRTVAR(ImageFilename, l_Player, "string name", "The image filename of this pilot", "string",
            "Player image filename, or empty string if handle is invalid")
{
	player_h* plr = nullptr;
	const char* filename = nullptr;
	if (!ade_get_args(L, "o|s", l_Player.GetPtr(&plr), &filename))
		return ade_set_error(L, "s", "");

	if (!plr->isValid())
		return ade_set_error(L, "s", "");

	if (ADE_SETTING_VAR && filename != nullptr) {
		strcpy_s(plr->get()->image_filename, filename);
	}

	return ade_set_args(L, "s", plr->get()->image_filename);
}

ADE_VIRTVAR(SingleSquadFilename, l_Player, "string name", "The singleplayer squad filename of this pilot", "string",
            "singleplayer squad image filename, or empty string if handle is invalid")
{
	player_h* plr = nullptr;
	const char* filename = nullptr;
	if (!ade_get_args(L, "o|s", l_Player.GetPtr(&plr), &filename))
		return ade_set_error(L, "s", "");

	if (!plr->isValid())
		return ade_set_error(L, "s", "");

	if (ADE_SETTING_VAR && filename != nullptr) {
		strcpy_s(plr->get()->s_squad_filename, filename);
	}

	return ade_set_args(L, "s", plr->get()->s_squad_filename);
}

ADE_VIRTVAR(MultiSquadFilename, l_Player, "string name", "The multiplayer squad filename of this pilot", "string",
            "Multiplayer squad image filename, or empty string if handle is invalid")
{
	player_h* plr = nullptr;
	const char* filename = nullptr;
	if (!ade_get_args(L, "o|s", l_Player.GetPtr(&plr), &filename))
		return ade_set_error(L, "s", "");

	if (!plr->isValid())
		return ade_set_error(L, "s", "");

	if (ADE_SETTING_VAR && filename != nullptr) {
		strcpy_s(plr->get()->m_squad_filename, filename);
	}

	return ade_set_args(L, "s", plr->get()->m_squad_filename);
}

ADE_VIRTVAR(IsMultiplayer, l_Player, "boolean value", "Determines if this player is currently configured for multiplayer.  Setting this does not change the game mode; the mode changes when the player next chooses the ready room or multiplayer in the main hall, or selects a pilot with ui.PilotSelect.selectPilot.", "boolean", "true if the player is in multiplayer mode, false otherwise or if the handle is invalid")
{
	player_h* plr = nullptr;
	bool value = false;
	if (!ade_get_args(L, "o|b", l_Player.GetPtr(&plr), &value))
		return ADE_RETURN_FALSE;

	if (!plr->isValid())
		return ADE_RETURN_FALSE;

	if (ADE_SETTING_VAR) {
		if (value) {
			plr->get()->flags |= PLAYER_FLAGS_IS_MULTI;
		} else {
			plr->get()->flags &= ~PLAYER_FLAGS_IS_MULTI;
		}
	}

	return ade_set_args(L, "b", (plr->get()->flags & PLAYER_FLAGS_IS_MULTI) != 0);
}

ADE_VIRTVAR(WasMultiplayer, l_Player, "boolean value", "Determines if this pilot was last used in multiplayer.  This is saved in the pilot file.", "boolean", "true if this is a multiplayer pilot, false otherwise or if the handle is invalid")
{
	player_h* plr = nullptr;
	bool value = false;
	if (!ade_get_args(L, "o|b", l_Player.GetPtr(&plr), &value))
		return ADE_RETURN_FALSE;

	if (!plr->isValid())
		return ADE_RETURN_FALSE;

	if (ADE_SETTING_VAR) {
		plr->get()->player_was_multi = value ? 1 : 0;
	}

	return ade_set_args(L, "b", plr->get()->player_was_multi != 0);
}

ADE_VIRTVAR(AutoAdvance,
	l_Player,
	"boolean value",
	"Determines if briefing stages should be auto advanced.",
	"boolean",
	"true if auto advance is enabled, false otherwise or if the handle is invalid")
{
	player_h* plr = nullptr;
	bool value = false;
	if (!ade_get_args(L, "o|b", l_Player.GetPtr(&plr), &value))
		return ADE_RETURN_FALSE;

	if (!plr->isValid())
		return ADE_RETURN_FALSE;

	if (ADE_SETTING_VAR) {
		plr->get()->auto_advance = value ? 1 : 0;
	}

	return ade_set_args(L, "b", plr->get()->auto_advance != 0);
}

ADE_VIRTVAR(ShowSkipPopup,
	l_Player,
	"boolean value",
	"Determines if the skip mission popup is shown for the current mission.",
	"boolean",
	"true if it should be shown, false otherwise or if the handle is invalid")
{
	player_h* plr = nullptr;
	bool value = false;
	if (!ade_get_args(L, "o|b", l_Player.GetPtr(&plr), &value))
		return ADE_RETURN_FALSE;

	if (!plr->isValid())
		return ADE_RETURN_FALSE;

	if (ADE_SETTING_VAR) {
		plr->get()->show_skip_popup = value ? 1 : 0;
	}

	return ade_set_args(L, "b", plr->get()->show_skip_popup != 0);
}

ADE_FUNC(getName, l_Player, NULL, "Gets current player name", "string", "Player name, or empty string if handle is invalid")
{
	player_h* plr = nullptr;
	if (!ade_get_args(L, "o", l_Player.GetPtr(&plr)))
		return ade_set_error(L, "s", "");

	if (!plr->isValid())
		return ade_set_error(L, "s", "");

	return ade_set_args(L, "s", plr->get()->callsign);
}

ADE_FUNC(getCampaignFilename, l_Player, NULL, "Gets current player campaign filename", "string", "Campaign name, or empty string if handle is invalid")
{
	player_h* plr = nullptr;
	if (!ade_get_args(L, "o", l_Player.GetPtr(&plr)))
		return ade_set_error(L, "s", "");

	if (!plr->isValid())
		return ade_set_error(L, "s", "");

	return ade_set_args(L, "s", plr->get()->current_campaign);
}

ADE_FUNC(getImageFilename, l_Player, NULL, "Gets current player image filename", "string", "Player image filename, or empty string if handle is invalid")
{
	player_h* plr = nullptr;
	if (!ade_get_args(L, "o", l_Player.GetPtr(&plr)))
		return ade_set_error(L, "s", "");

	if (!plr->isValid())
		return ade_set_error(L, "s", "");

	return ade_set_args(L, "s", plr->get()->image_filename);
}

ADE_FUNC(getMainHallName, l_Player, NULL, "Gets player's current main hall name", "string", "Main hall name, or name of first mainhall in campaign if something goes wrong")
{
	SCP_string hallname;
	// FS2-->Lua
	int idx = (Campaign.next_mission == -1) ? 0 : Campaign.next_mission;
	if (Campaign.missions.in_bounds(idx)) {
		hallname = Campaign.missions[idx].main_hall;
	}

	return ade_set_args(L, "s", hallname.c_str());
}

// use getMainHallName if at all possible.
ADE_FUNC(getMainHallIndex, l_Player, nullptr, "Gets player's current main hall number", "number", "Main hall index, or index of first mainhall in campaign if something goes wrong.  This is a 0-based index, where -1 means not found, as opposed to a Lua 1-based index, where 0 means not found")
{
	int hallnum = 0;
	//FS2-->Lua
	int idx = (Campaign.next_mission == -1) ? 0 : Campaign.next_mission;
	if (Campaign.missions.in_bounds(idx)) {
		hallnum = main_hall_get_index(Campaign.missions[idx].main_hall);
	} else {
		hallnum = main_hall_get_index("");
	}

	return ade_set_args(L, "i", hallnum);
}

ADE_FUNC(getSquadronName, l_Player, NULL, "Gets current player squad name", "string", "Squadron name, or empty string if handle is invalid")
{
	player_h* plr = nullptr;
	if (!ade_get_args(L, "o", l_Player.GetPtr(&plr)))
		return ade_set_error(L, "s", "");

	if (!plr->isValid())
		return ade_set_error(L, "s", "");

	return ade_set_args(L, "s", plr->get()->s_squad_name);
}

ADE_FUNC(getMultiSquadronName, l_Player, NULL, "Gets current player multi squad name", "string", "Squadron name, or empty string if handle is invalid")
{
	player_h* plr = nullptr;
	if (!ade_get_args(L, "o", l_Player.GetPtr(&plr)))
		return ade_set_error(L, "s", "");

	if (!plr->isValid())
		return ade_set_error(L, "s", "");

	return ade_set_args(L, "s", plr->get()->m_squad_name);
}

ADE_FUNC(loadCampaignSavefile, l_Player, "string campaign = \"<current>\"", "Loads the specified campaign save file.  If the save file is for a campaign other than the one currently loaded, its mission data is discarded, and saving is blocked until a save file for the loaded campaign is loaded or the save data is cleared.",
         "boolean", "true on success, false otherwise")
{
	player_h* plh = nullptr;
	const char* savefile = nullptr;
	if (!ade_get_args(L, "o|s", l_Player.GetPtr(&plh), &savefile)) {
		return ADE_RETURN_FALSE;
	}

	if (!plh->isValid()) {
		return ADE_RETURN_FALSE;
	}

	char temp_buffer[MAX_FILENAME_LEN + 1];	// see current_campaign field in player class

	if (savefile == nullptr) {
		savefile = plh->get()->current_campaign;
	} else {
		memset(temp_buffer, 0, sizeof(temp_buffer));
		strncpy(temp_buffer, savefile, MAX_FILENAME_LEN);

		// drop the extension if it exists
		auto p = stristr(temp_buffer, FS_CAMPAIGN_FILE_EXT);
		if (p) {
			*p = '\0';
			savefile = temp_buffer;
		}
	}

	pilotfile loader;
	if (!loader.load_savefile(plh->get(), savefile)) {
		return ADE_RETURN_FALSE;
	}

	return ADE_RETURN_TRUE;
}

ADE_FUNC(loadCampaign, l_Player, "string campaign", "Loads the specified campaign file and return to it's mainhall.", "boolean", "true on success, false otherwise")
{
	player_h* plh = nullptr;
	const char* filename = nullptr;
	if (!ade_get_args(L, "os", l_Player.GetPtr(&plh), &filename)) {
		return ADE_RETURN_FALSE;
	}

	if (!plh->isValid()) {
		return ADE_RETURN_FALSE;
	}

	player* pl = plh->get();

	strcpy_s(pl->current_campaign, filename); // track new campaign for player

	// attempt to load the campaign
	const int load_status = mission_campaign_load(filename, nullptr, pl);

	// see if we successfully loaded this campaign and it's at the beginning
	if (load_status == 0 && Campaign.prev_mission < 0) {
		// Goober5000 - reinitialize tech database if needed
		if ((Campaign.flags & CF_CUSTOM_TECH_DATABASE) || !stricmp(Campaign.filename, "freespace2")) {
			// reset tech database to what's in the tables
			tech_reset_to_default();

			// write the savefile so that we don't later load a stale techroom
			Pilot.save_savefile();
		}

		if (OnCampaignBeginHook->isActive()) {
			OnCampaignBeginHook->run(scripting::hook_param_list(scripting::hook_param("Campaign", 's', Campaign.filename)));
		}
	}

	// that's all we need to do for now; the campaign loading status will be checked again when we try to load the
	// campaign in the ready room

	gameseq_post_event(GS_EVENT_MAIN_MENU);

	return ADE_RETURN_TRUE;
}

scoring_stats_h::scoring_stats_h() = default;
scoring_stats_h::scoring_stats_h(std::shared_ptr<player> plr)
	: _plr(std::move(plr))
{}
scoring_stats_h scoring_stats_h::nonOwning(player* plr)
{
	return scoring_stats_h(plr != nullptr ? non_owning_player(plr) : nullptr);
}
bool scoring_stats_h::isValid() const { return _plr != nullptr; }
scoring_struct* scoring_stats_h::get() { return &_plr->stats; }
player* scoring_stats_h::getPlayer() { return _plr.get(); }

ADE_OBJ(l_ScoringStats, scoring_stats_h, "scoring_stats", "Player related scoring stats.  The mission stats cannot be changed in multiplayer.");

bool scoring_setter_blocked()
{
	if (!(Game_mode & GM_MULTIPLAYER))
		return false;

	static bool logged = false;
	if (!logged)
	{
		mprintf(("Lua attempted to change scoring data in multiplayer; this is not allowed and has been ignored\n"));
		logged = true;
	}
	return true;
}

// The ship class in argument 2, given as a shipclass handle or a class name; -1 if it is not a valid class
static int get_shipclass_arg(lua_State* L)
{
	if (lua_isstring(L, 2))
		return ship_info_lookup(lua_tostring(L, 2));

	int ship_idx = -1;
	if (!ade_get_args(L, "*o", l_Shipclass.Get(&ship_idx)))
		return -1;

	return ship_idx;
}

ADE_VIRTVAR(Score, l_ScoringStats, "number", "The current score.", "number", "The score value")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	return ade_set_args(L, "i", ssh->get()->score);
}

ADE_VIRTVAR(PrimaryShotsFired, l_ScoringStats, "number", "The number of primary shots that have been fired.", "number",
            "The score value")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	return ade_set_args(L, "i", ssh->get()->p_shots_fired);
}

ADE_VIRTVAR(PrimaryShotsHit, l_ScoringStats, "number", "The number of primary shots that have hit.", "number",
            "The score value")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	return ade_set_args(L, "i", ssh->get()->p_shots_hit);
}

ADE_VIRTVAR(PrimaryFriendlyHit, l_ScoringStats, "number", "The number of primary friendly fire hits.", "number",
            "The score value")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	return ade_set_args(L, "i", ssh->get()->p_bonehead_hits);
}

ADE_VIRTVAR(SecondaryShotsFired, l_ScoringStats, "number", "The number of secondary shots that have been fired.",
            "number", "The score value")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	return ade_set_args(L, "i", ssh->get()->s_shots_fired);
}

ADE_VIRTVAR(SecondaryShotsHit, l_ScoringStats, "number", "The number of secondary shots that have hit.", "number",
            "The score value")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	return ade_set_args(L, "i", ssh->get()->s_shots_hit);
}

ADE_VIRTVAR(SecondaryFriendlyHit, l_ScoringStats, "number", "The number of secondary friendly fire hits.", "number",
            "The score value")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	return ade_set_args(L, "i", ssh->get()->s_bonehead_hits);
}

ADE_VIRTVAR(TotalKills, l_ScoringStats, "number", "The total number of valid kills, which do not include friendly kills.", "number", "The score value")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	return ade_set_args(L, "i", ssh->get()->kill_count_ok);
}

ADE_VIRTVAR(Assists, l_ScoringStats, "number", "The total number of assists.", "number", "The score value")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	return ade_set_args(L, "i", ssh->get()->assists);
}

ADE_VIRTVAR(AllKills, l_ScoringStats, "number", "The total number of kills, including friendly kills.", "number", "The kill count")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh)))
		return ade_set_error(L, "i", -1);

	if (!ssh->isValid())
		return ade_set_error(L, "i", -1);

	return ade_set_args(L, "i", ssh->get()->kill_count);
}

ADE_VIRTVAR(FriendlyKills, l_ScoringStats, "number", "The total number of friendly kills.", "number", "The kill count")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh)))
		return ade_set_error(L, "i", -1);

	if (!ssh->isValid())
		return ade_set_error(L, "i", -1);

	return ade_set_args(L, "i", ssh->get()->bonehead_kills);
}

ADE_FUNC(getShipclassKills, l_ScoringStats, "shipclass|string class",
         "Returns the number of valid (non-friendly) kills of a specific ship class recorded in this statistics structure.  The class may be given as a shipclass handle or a ship class name.", "number",
         "The kills for that specific ship class")
{
	using namespace luacpp;

	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh)))
		return ade_set_error(L, "i", -1);

	if (!ssh->isValid())
		return ade_set_error(L, "i", -1);

	int ship_idx = get_shipclass_arg(L);
	if (!Ship_info.in_bounds(ship_idx))
		return ade_set_error(L, "i", -1);

	return ade_set_args(L, "i", ssh->get()->kills[ship_idx]);
}

//This is per mission stats
ADE_VIRTVAR(MissionPrimaryShotsFired,
	l_ScoringStats,
	"number",
	"The number of primary shots that have been fired in the current mission.",
	"number",
	"The score value")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv)) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	if (ADE_SETTING_VAR && !scoring_setter_blocked()) {
		if (setv < 0) {
			setv = 0;
		}
		ssh->get()->mp_shots_fired = setv;
	}

	return ade_set_args(L, "i", ssh->get()->mp_shots_fired);
}

ADE_VIRTVAR(MissionPrimaryShotsHit,
	l_ScoringStats,
	"number",
	"The number of primary shots that have hit in the current mission.",
	"number",
	"The score value")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv)) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	if (ADE_SETTING_VAR && !scoring_setter_blocked()) {
		if (setv < 0) {
			setv = 0;
		}
		ssh->get()->mp_shots_hit = setv;
	}

	return ade_set_args(L, "i", ssh->get()->mp_shots_hit);
}

ADE_VIRTVAR(MissionPrimaryFriendlyHit,
	l_ScoringStats,
	"number",
	"The number of primary friendly fire hits in the current mission.",
	"number",
	"The score value")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv)) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	if (ADE_SETTING_VAR && !scoring_setter_blocked()) {
		if (setv < 0) {
			setv = 0;
		}
		ssh->get()->mp_bonehead_hits = setv;
	}

	return ade_set_args(L, "i", ssh->get()->mp_bonehead_hits);
}

ADE_VIRTVAR(MissionSecondaryShotsFired,
	l_ScoringStats,
	"number",
	"The number of secondary shots that have been fired in the current mission.",
	"number",
	"The score value")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv)) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	if (ADE_SETTING_VAR && !scoring_setter_blocked()) {
		if (setv < 0) {
			setv = 0;
		}
		ssh->get()->ms_shots_fired = setv;
	}

	return ade_set_args(L, "i", ssh->get()->ms_shots_fired);
}

ADE_VIRTVAR(MissionSecondaryShotsHit,
	l_ScoringStats,
	"number",
	"The number of secondary shots that have hit in the current mission.",
	"number",
	"The score value")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv)) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	if (ADE_SETTING_VAR && !scoring_setter_blocked()) {
		if (setv < 0) {
			setv = 0;
		}
		ssh->get()->ms_shots_hit = setv;
	}

	return ade_set_args(L, "i", ssh->get()->ms_shots_hit);
}

ADE_VIRTVAR(MissionSecondaryFriendlyHit,
	l_ScoringStats,
	"number",
	"The number of secondary friendly fire hits in the current mission.",
	"number",
	"The score value")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv)) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	if (ADE_SETTING_VAR && !scoring_setter_blocked()) {
		if (setv < 0) {
			setv = 0;
		}
		ssh->get()->ms_bonehead_hits = setv;
	}

	return ade_set_args(L, "i", ssh->get()->ms_bonehead_hits);
}

ADE_VIRTVAR(MissionTotalKills, l_ScoringStats, "number", "The total number of valid kills in the current mission, which do not include friendly kills.", "number", "The score value")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv)) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	if (ADE_SETTING_VAR && !scoring_setter_blocked()) {
		if (setv < 0) {
			setv = 0;
		}
		ssh->get()->m_kill_count_ok = setv;
	}

	return ade_set_args(L, "i", ssh->get()->m_kill_count_ok);
}

ADE_VIRTVAR(MissionAssists, l_ScoringStats, "number", "The total number of assists in the current mission.", "number", "The score value")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv)) {
		return ade_set_error(L, "i", -1);
	}

	if (!ssh->isValid()) {
		return ade_set_error(L, "i", -1);
	}

	if (ADE_SETTING_VAR && !scoring_setter_blocked()) {
		if (setv < 0) {
			setv = 0;
		}
		ssh->get()->m_assists = setv;
	}

	return ade_set_args(L, "i", ssh->get()->m_assists);
}

ADE_VIRTVAR(MissionScore, l_ScoringStats, "number", "The score earned in the current mission.", "number", "The score value")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv))
		return ade_set_error(L, "i", -1);

	if (!ssh->isValid())
		return ade_set_error(L, "i", -1);

	// unlike the counters, the score can legitimately be negative (friendly kills subtract from it)
	if (ADE_SETTING_VAR && !scoring_setter_blocked())
		ssh->get()->m_score = setv;

	return ade_set_args(L, "i", ssh->get()->m_score);
}

ADE_VIRTVAR(MissionAllKills, l_ScoringStats, "number", "The total number of kills in the current mission, including friendly kills.", "number", "The kill count")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv))
		return ade_set_error(L, "i", -1);

	if (!ssh->isValid())
		return ade_set_error(L, "i", -1);

	if (ADE_SETTING_VAR && !scoring_setter_blocked())
	{
		if (setv < 0)
			setv = 0;
		ssh->get()->m_kill_count = setv;
	}

	return ade_set_args(L, "i", ssh->get()->m_kill_count);
}

ADE_VIRTVAR(MissionFriendlyKills, l_ScoringStats, "number", "The number of friendly kills in the current mission.", "number", "The kill count")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv))
		return ade_set_error(L, "i", -1);

	if (!ssh->isValid())
		return ade_set_error(L, "i", -1);

	if (ADE_SETTING_VAR && !scoring_setter_blocked())
	{
		if (setv < 0)
			setv = 0;
		ssh->get()->m_bonehead_kills = setv;
	}

	return ade_set_args(L, "i", ssh->get()->m_bonehead_kills);
}

ADE_VIRTVAR(MissionDeaths, l_ScoringStats, "number", "The number of times the player has died in the current mission.", "number", "The death count")
{
	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o|i", l_ScoringStats.GetPtr(&ssh), &setv))
		return ade_set_error(L, "i", -1);

	if (!ssh->isValid())
		return ade_set_error(L, "i", -1);

	if (ADE_SETTING_VAR && !scoring_setter_blocked())
	{
		if (setv < 0)
			setv = 0;
		ssh->get()->m_player_deaths = setv;
	}

	return ade_set_args(L, "i", ssh->get()->m_player_deaths);
}

ADE_VIRTVAR(MissionMedalEarned,
	l_ScoringStats,
	"string",
	"The name of the medal granted in the current mission, or an empty string if none.  Setting an empty string clears it; setting a name that is not in medals.tbl leaves it unchanged.",
	"string",
	"The medal name, or an empty string if none")
{
	scoring_stats_h* ssh = nullptr;
	const char* name = nullptr;
	if (!ade_get_args(L, "o|s", l_ScoringStats.GetPtr(&ssh), &name))
		return ade_set_error(L, "s", "");

	if (!ssh->isValid())
		return ade_set_error(L, "s", "");

	if (ADE_SETTING_VAR && name != nullptr && !scoring_setter_blocked())
	{
		if (*name == '\0')
			ssh->get()->m_medal_earned = -1;
		else
		{
			int medal = medals_info_lookup(name);
			if (medal >= 0)
				ssh->get()->m_medal_earned = medal;
			else
				Warning(LOCATION, "MissionMedalEarned: no medal named '%s'; leaving it unchanged", name);
		}
	}

	int medal = ssh->get()->m_medal_earned;
	return ade_set_args(L, "s", SCP_vector_inbounds(Medals, medal) ? Medals[medal].name : "");
}

ADE_VIRTVAR(MissionPromotionGranted,
	l_ScoringStats,
	"boolean",
	"Whether a promotion has been granted in the current mission, as by the grant-promotion SEXP.",
	"boolean",
	"True if a promotion has been granted, false otherwise or if the handle is invalid")
{
	scoring_stats_h* ssh = nullptr;
	bool value = false;
	if (!ade_get_args(L, "o|b", l_ScoringStats.GetPtr(&ssh), &value))
		return ADE_RETURN_FALSE;

	if (!ssh->isValid())
		return ADE_RETURN_FALSE;

	// the promotion is tracked in the player's flags, not in the stats
	auto plr = ssh->getPlayer();
	if (ADE_SETTING_VAR && !scoring_setter_blocked())
	{
		if (value)
			plr->flags |= PLAYER_FLAGS_PROMOTED;
		else
			plr->flags &= ~PLAYER_FLAGS_PROMOTED;
	}

	return ade_set_args(L, "b", (plr->flags & PLAYER_FLAGS_PROMOTED) != 0);
}

ADE_FUNC(getMissionShipclassKills,
	l_ScoringStats,
	"shipclass|string class",
	"Returns the number of valid (non-friendly) kills of a specific ship class recorded in this statistics structure for the current mission.  The class may be given as a shipclass handle or a ship class name.",
	"number",
	"The kills for that specific ship class")
{
	using namespace luacpp;

	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh)))
		return ade_set_error(L, "i", -1);

	if (!ssh->isValid())
		return ade_set_error(L, "i", -1);

	int ship_idx = get_shipclass_arg(L);
	if (!Ship_info.in_bounds(ship_idx))
		return ade_set_error(L, "i", -1);

	return ade_set_args(L, "i", ssh->get()->m_okKills[ship_idx]);
}

ADE_FUNC(setMissionShipclassKills,
	l_ScoringStats,
	"shipclass|string class, number kills",
	"Sets the number of valid (non-friendly) kills of a specific ship class recorded in this statistics structure for the current mission.  The class may be given as a shipclass handle or a ship class name.  Returns true if successful.",
	"boolean",
	"True if successful")
{
	using namespace luacpp;

	scoring_stats_h* ssh = nullptr;
	int setv = 0;
	if (!ade_get_args(L, "o*i", l_ScoringStats.GetPtr(&ssh), &setv))
		return ADE_RETURN_FALSE;

	if (!ssh->isValid())
		return ADE_RETURN_FALSE;

	int ship_idx = get_shipclass_arg(L);
	if (!Ship_info.in_bounds(ship_idx))
		return ADE_RETURN_FALSE;

	if (scoring_setter_blocked())
		return ADE_RETURN_FALSE;

	if (setv < 0)
		setv = 0;
	ssh->get()->m_okKills[ship_idx] = setv;

	return ADE_RETURN_TRUE;
}

ADE_VIRTVAR(Medals,
	l_ScoringStats,
	nullptr,
	"Gets a table of medals that the player has earned. The number returned is the number of times the player has won that medal. "
	"The index position in the table is an index into Medals.",
	"{ number => number ... }",
	"The medals table")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ADE_RETURN_NIL;
	}

	auto table = luacpp::LuaTable::create(L);
	if (!ssh->isValid()) {
		return ade_set_error(L, "t", &table);
	}

	if (ADE_SETTING_VAR) {
		LuaError(L, "This property is read only.");
	}

	for (int i = 0; i < (int)Medals.size(); i++) {
		table.addValue(i + 1, ssh->get()->medal_counts[i]); // translate to Lua index
	}

	return ade_set_args(L, "t", &table);
}

ADE_VIRTVAR(Rank,
	l_ScoringStats,
	nullptr, 
	"Returns the player's current rank",
	"rank",
	"The current rank")
{
	scoring_stats_h* ssh = nullptr;
	if (!ade_get_args(L, "o", l_ScoringStats.GetPtr(&ssh))) {
		return ADE_RETURN_NIL;
	}
	if (!ssh->isValid()) {
		return ade_set_error(L, "o", l_Rank.Set(rank_h()));
	}

	if (ADE_SETTING_VAR) {
		LuaError(L, "This property is read only.");
	}

	int rank_index = verify_rank(ssh->get()->rank);
	return ade_set_args(L, "o", l_Rank.Set(rank_h(rank_index)));
}

}
