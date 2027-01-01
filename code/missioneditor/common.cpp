// methods and members common to any mission editor FSO may have
#include "common.h"
#include "ai/ai.h"
#include "ai/aigoals.h"
#include "asteroid/asteroid.h"
#include "cfile/cfile.h"
#include "cmdline/cmdline.h"
#include "controlconfig/controlsconfig.h"
#include "globalincs/linklist.h"
#include "mission/missionparse.h"
#include "iff_defs/iff_defs.h"
#include "io/cursor.h"
#include "jumpnode/jumpnode.h"
#include "localization/fhash.h"
#include "mission/missionbriefcommon.h"
#include "mission/missioncampaign.h"
#include "model/model.h"
#include "object/object.h"
#include "object/objectdock.h"
#include "object/waypoint.h"
#include "parse/sexp.h"
#include "render/batching.h"
#include "ship/ship.h"
#include "weapon/weapon.h"

#include <algorithm>
#include <cstdlib>

// to keep track of data
char Voice_abbrev_briefing[NAME_LENGTH];
char Voice_abbrev_campaign[NAME_LENGTH];
char Voice_abbrev_command_briefing[NAME_LENGTH];
char Voice_abbrev_debriefing[NAME_LENGTH];
char Voice_abbrev_message[NAME_LENGTH];
char Voice_abbrev_mission[NAME_LENGTH];
bool Voice_no_replace_filenames;
SCP_string Voice_script_entry_format;
int Voice_export_selection; // 0=everything, 1=cmd brief, 2=brief, 3=debrief, 4=messages
bool Voice_group_messages;

SCP_string Voice_script_default_string = "Sender: $sender\r\nPersona: $persona\r\nFile: $filename\r\nMessage: $message";
SCP_string Voice_script_instructions_string = "$name - name of the message\r\n"
                                              "$filename - name of the message file\r\n"
                                              "$message - text of the message\r\n"
                                              "$persona - persona of the sender\r\n"
                                              "$sender - name of the sender\r\n"
                                              "$note - message notes\r\n\r\n"
                                              "Note that $persona and $sender will only appear for the Message section.";

float normalize_degrees(float deg)
{
	while (deg < -180.0f)
		deg += 360.0f;
	while (deg > 180.0f)
		deg -= 360.0f;
	// check for negative zero
	if (deg == -0.0f)
		deg = 0.0f;
	return deg;
}

void time_to_mission_info_string(const std::tm* src, char* dest, size_t dest_max_len)
{
	std::strftime(dest, dest_max_len, "%x at %X", src);
}

int mission_parse_date(const char *date)
{
	int month, day, year;

	// the inverse of time_to_mission_info_string(); %x in the C locale is MM/DD/YY
	if (sscanf(date, "%d/%d/%d", &month, &day, &year) != 3)
		return -1;

	if (month < 1 || month > 12 || day < 1 || day > 31 || year < 0)
		return -1;

	if (year < 70)
		year += 2000;
	else if (year < 100)
		year += 1900;

	return year * 10000 + month * 100 + day;
}

time_t mission_file_time(const char* pathname)
{
	if (pathname == nullptr || *pathname == '\0')
		return 0;

	// cfile only treats a path as absolute if it uses the native separator, and Qt gives us '/' on Windows too
	SCP_string native_path = pathname;
	std::replace(native_path.begin(), native_path.end(), '/', DIR_SEPARATOR_CHAR);

	const auto location = cf_find_file_location(native_path.c_str(), CF_TYPE_ANY);
	return location.found ? location.m_time : 0;
}

bool mission_paths_match(const char* path1, const char* path2)
{
	SCP_string native_path1 = path1;
	SCP_string native_path2 = path2;
	std::replace(native_path1.begin(), native_path1.end(), '/', DIR_SEPARATOR_CHAR);
	std::replace(native_path2.begin(), native_path2.end(), '/', DIR_SEPARATOR_CHAR);

#ifdef _WIN32
	return stricmp(native_path1.c_str(), native_path2.c_str()) == 0;
#else
	return native_path1 == native_path2;
#endif
}

bool autosave_has_unsaved_changes(const mission_autosave_info& autosave, const char* pathname)
{
	// An autosave of a mission that had just been opened or saved matches the file, so it holds nothing to recover.
	// If the file has changed since the autosave, the autosave is based on an older version of it.
	return autosave.found && autosave.unsaved_changes && !autosave.source_file.empty()
		&& mission_paths_match(autosave.source_file.c_str(), pathname)
		&& autosave.source_time == mission_file_time(pathname);
}

bool read_mission_identity(const char* pathname, SCP_string& created, SCP_string* name, mission_autosave_info* autosave)
{
	if (autosave != nullptr) {
		*autosave = mission_autosave_info();
	}

	CFILE* file = cfopen(pathname, "rb");
	const size_t file_len = (file != nullptr) ? static_cast<size_t>(std::max(cfilelength(file), 0)) : 0;
	if (file != nullptr) {
		cfclose(file);
	}
	// read_file_text() does not close an empty file
	if (file_len == 0) {
		return false;
	}

	// our own buffers, because saving takes the open mission's comments from Parse_text_raw; sized as in
	// bm_load_and_parse_eff()
	const size_t raw_len = file_len + file_len / 7 + 16;
	SCP_vector<char> text_raw(raw_len, '\0');
	SCP_vector<char> text(Unicode_text_mode ? raw_len : raw_len * 2, '\0');

	PauseParseGuard guard(text.data(), pathname);
	try {
		read_file_text(pathname, CF_TYPE_ANY, text.data(), text_raw.data());
	} catch (const parse::ParseException& e) {
		mprintf(("Unable to read '%s'!  Error message = %s.\n", pathname, e.what()));
		return false;
	}

	// as in parse_mission_info(), skip any text at the top of the file
	if (autosave != nullptr && skip_to_string("#Autosave Info", "#Mission Info") == 1) {
		try {
			if (optional_string("$Source File:")) {
				stuff_string(autosave->source_file, F_RAW);
				drop_white_space(autosave->source_file);
				auto& source = autosave->source_file;
				if (source.size() >= 2 && source.front() == '"' && source.back() == '"')
					source = source.substr(1, source.size() - 2);
			}
			bool have_time = false, have_unsaved = false;
			if (optional_string("$Source Time:")) {
				SCP_string time_str;
				stuff_string(time_str, F_RAW);
				autosave->source_time = static_cast<time_t>(std::strtoll(time_str.c_str(), nullptr, 10));
				have_time = true;
			}
			if (optional_string("$Unsaved Changes:")) {
				stuff_boolean(&autosave->unsaved_changes);
				have_unsaved = true;
			}
			autosave->found = have_time && have_unsaved;
		} catch (const parse::ParseException& e) {
			mprintf(("Unable to read the autosave information in '%s'!  Error message = %s.\n", pathname, e.what()));
			*autosave = mission_autosave_info();
		}
	}

	SCP_string mission_name;
	if (skip_to_string("#Mission Info") != 1 || skip_to_string("$Name:", "#") != 1) {
		return false;
	}
	stuff_string(mission_name, F_NAME);
	if (skip_to_string("$Created:", "#") != 1) {
		return false;
	}
	char stamp[DATE_TIME_LENGTH];
	stuff_string(stamp, F_DATE, DATE_TIME_LENGTH);

	created = stamp;
	if (name != nullptr) {
		*name = mission_name;
	}
	return true;
}

void stuff_special_arrival_anchor_name(char* buf, int iff_index, int restrict_to_players, bool retail_format)
{
	const char* iff_name = Iff_info[iff_index].iff_name;

	// stupid retail hack
	if (retail_format && !stricmp(iff_name, "hostile") && !restrict_to_players)
		iff_name = "enemy";

	if (restrict_to_players)
		sprintf(buf, "<any %s player>", iff_name);
	else
		sprintf(buf, "<any %s>", iff_name);

	strlwr(buf);
}

void stuff_special_arrival_anchor_name(char* buf, int anchor_num, bool retail_format)
{
	// filter out iff
	int iff_index = anchor_num;
	iff_index &= ~ANCHOR_SPECIAL_ARRIVAL;
	iff_index &= ~ANCHOR_SPECIAL_ARRIVAL_PLAYER;

	// filter players
	int restrict_to_players = (anchor_num & ANCHOR_SPECIAL_ARRIVAL_PLAYER);

	// get name
	stuff_special_arrival_anchor_name(buf, iff_index, restrict_to_players, retail_format);
}

// Ship and wing arrival and departure anchors should always be ship registry entry indexes, except for a very brief window during mission parsing.
// But FRED and QtFRED dialogs use ship indexes instead.  So, rather than refactor all the dialogs, this converts between the two.  If an anchor
// is a valid ship registry index, the equivalent ship index is returned; otherwise the special value (-1 or a flag) is returned instead.
// An anchor to a deleted ship also gives -1.
int anchor_to_target(anchor_t anchor)
{
	// another ship may have the deleted one's index by now
	if (anchor_ship_was_deleted(anchor))
		return -1;

	auto anchor_entry = ship_registry_get(anchor);
	return anchor_entry ? anchor_entry->shipnum : anchor.value();
}

bool anchor_ship_was_deleted(anchor_t anchor)
{
	auto anchor_entry = ship_registry_get(anchor);
	return anchor_entry && anchor_entry->name[0] == '<';
}

void clear_anchor_paths(int ship)
{
	const anchor_t anchor = target_to_anchor(ship);

	auto clear_paths = [anchor](auto& user) {
		if (user.arrival_anchor == anchor)
			user.arrival_path_mask = 0;
		if (user.departure_anchor == anchor)
			user.departure_path_mask = 0;
	};

	for (auto* so : list_range(&Ship_obj_list))
		clear_paths(Ships[Objects[so->objnum].instance]);
	for (auto& w : Wings)
		clear_paths(w);
}

void rename_asteroid_target(const char* old_name, const char* new_name)
{
	for (auto& target : Asteroid_field.target_names) {
		if (stricmp(target.c_str(), old_name) == 0)
			target = new_name;
	}
}

// Ship and wing arrival and departure anchors should always be ship registry entry indexes, except for a very brief window during mission parsing.
// But FRED and QtFRED dialogs use ship indexes instead.  So, rather than refactor all the dialogs, this converts between the two.  If a target
// is a valid ship index, the equivalent ship registry index is returned; otherwise the special value (-1 or a flag) is returned instead.
anchor_t target_to_anchor(int target)
{
	if (target >= 0 && target < MAX_SHIPS)
		return anchor_t(ship_registry_get_index(Ships[target].ship_name));
	else
		return anchor_t(target);
}

bool set_anchor_target(anchor_t& anchor, int& path_mask, int target)
{
	const anchor_t new_anchor = target_to_anchor(target);
	if (anchor == new_anchor)
		return false;

	anchor = new_anchor;
	path_mask = 0;
	return true;
}

void update_custom_wing_indexes()
{
	int i;

	for (i = 0; i < MAX_STARTING_WINGS; i++)
		Starting_wings[i] = wing_name_lookup(Starting_wing_names[i], 1);

	for (i = 0; i < MAX_SQUADRON_WINGS; i++)
		Squadron_wings[i] = wing_name_lookup(Squadron_wing_names[i], 1);

	for (i = 0; i < MAX_TVT_WINGS; i++)
		TVT_wings[i] = wing_name_lookup(TVT_wing_names[i], 1);
}

void generate_ship_usage_list_team(int team, SCP_map<int, int>& usage)
{
	usage.clear();

	if (The_mission.game_type & MISSION_TYPE_MULTI_TEAMS)
	{
		Assert(team >= 0 && team < MAX_TVT_TEAMS);

		for (int i = 0; i < MAX_TVT_WINGS_PER_TEAM; i++)
			generate_ship_usage_list_wing(TVT_wings[(team * MAX_TVT_WINGS_PER_TEAM) + i], usage);
	}
	else
	{
		for (int starting_wing: Starting_wings)
			generate_ship_usage_list_wing(starting_wing, usage);
	}
}

void generate_ship_usage_list_wing(int wing_num, SCP_map<int, int>& usage)
{
	int i;

	if (wing_num < 0) {
		return;
	}

	i = Wings[wing_num].wave_count;
	while (i--) {
		usage[Ships[Wings[wing_num].ship_index[i]].ship_info_index]++;
	}
}

void generate_weaponry_usage_list_team(int team, SCP_map<int, int>& usage)
{
	int i;

	usage.clear();

	if (The_mission.game_type & MISSION_TYPE_MULTI_TEAMS) {
		Assert(team >= 0 && team < MAX_TVT_TEAMS);

		for (i = 0; i < MAX_TVT_WINGS_PER_TEAM; i++) {
			generate_weaponry_usage_list_wing(TVT_wings[(team * MAX_TVT_WINGS_PER_TEAM) + i], usage);
		}
	} else {
		for (i = 0; i < MAX_STARTING_WINGS; i++) {
			generate_weaponry_usage_list_wing(Starting_wings[i], usage);
		}
	}
}

void generate_weaponry_usage_list_wing(int wing_num, SCP_map<int, int>& usage)
{
	int i, j;
	ship_weapon* swp;

	if (wing_num < 0) {
		return;
	}

	i = Wings[wing_num].wave_count;
	while (i--) {
		swp = &Ships[Wings[wing_num].ship_index[i]].weapons;
		j = swp->num_primary_banks;
		while (j--) {
			if (Weapon_info.in_bounds(swp->primary_bank_weapons[j])) {
				usage[swp->primary_bank_weapons[j]]++;
			}
		}

		j = swp->num_secondary_banks;
		while (j--) {
			if (Weapon_info.in_bounds(swp->secondary_bank_weapons[j])) {
				usage[swp->secondary_bank_weapons[j]] +=
					sz2i(floor((swp->secondary_bank_ammo[j] * swp->secondary_bank_capacity[j] / 100.0f /
								   Weapon_info[swp->secondary_bank_weapons[j]].cargo_size) + 0.5f));
			}
		}
	}
}

void ensure_valid_player_start_shipnum()
{
	// nothing to do if the current player start is still valid
	if (Player_start_shipnum >= 0 && Player_start_shipnum < MAX_SHIPS
		&& Ships[Player_start_shipnum].objnum >= 0
		&& Objects[Ships[Player_start_shipnum].objnum].type == OBJ_START)
	{
		return;
	}

	// otherwise repoint to the first remaining player start, or -1 if there are none
	Player_start_shipnum = -1;
	for (auto *objp : list_range(&obj_used_list))
	{
		if (objp->type == OBJ_START)
		{
			Player_start_shipnum = objp->instance;
			break;
		}
	}
}

bool set_single_player_start(int objnum)
{
	if (objnum < 0 || objnum >= MAX_OBJECTS
		|| (Objects[objnum].type != OBJ_SHIP && Objects[objnum].type != OBJ_START))
	{
		Assertion(false, "set_single_player_start() called for object %d, which is not a ship", objnum);
		return false;
	}

	bool changed = false;

	for (auto *objp : list_range(&obj_used_list))
	{
		if (objp->type != OBJ_SHIP && objp->type != OBJ_START)
			continue;

		if (OBJ_INDEX(objp) == objnum)
		{
			// set as player ship
			if (objp->type != OBJ_START)
			{
				objp->type = OBJ_START;
				Player_starts++;
				changed = true;
			}
			objp->flags.set(Object::Object_Flags::Player_ship);
		}
		else
		{
			// set as regular ship
			if (objp->type == OBJ_START)
			{
				objp->type = OBJ_SHIP;
				Player_starts--;
				changed = true;
			}
			objp->flags.remove(Object::Object_Flags::Player_ship);
		}
	}

	ensure_valid_player_start_shipnum();

	return changed;
}

SCP_string check_name_conflict(const char *entity_type, const char *name, int exclude_ship, int exclude_wing, int exclude_waypoint_list, int exclude_jump_node)
{
	SCP_string msg;

	// Name must not be empty
	if (name[0] == '\0') {
		msg += "This ";
		msg += entity_type;
		msg += " name cannot be empty";
		return msg;
	}

	// Check wings
	for (int i = 0; i < MAX_WINGS; i++) {
		if (Wings[i].wave_count && i != exclude_wing && !stricmp(Wings[i].name, name)) {
			msg += "This ";
			msg += entity_type;
			msg += " name is already being used by ";
			msg += (exclude_wing >= 0) ? "another wing" : "a wing";
			return msg;
		}
	}

	// Check ships
	for (auto ptr: list_range(&obj_used_list)) {
		if ((ptr->type == OBJ_SHIP || ptr->type == OBJ_START) && ptr->instance != exclude_ship) {
			if (!stricmp(Ships[ptr->instance].ship_name, name)) {
				msg += "This ";
				msg += entity_type;
				msg += " name is already being used by ";
				msg += (exclude_ship >= 0) ? "another ship" : "a ship";
				return msg;
			}
		}
	}

	// A renamed wing renames its ships too
	if (exclude_wing >= 0 && strcmp(Wings[exclude_wing].name, name) != 0) {
		for (int i = 1; i <= MAX_SHIPS_PER_WING; i++) {
			SCP_string member_name;
			wing_bash_ship_name(member_name, name, i);
			const int ship_num = ship_name_lookup(member_name.c_str(), 1);
			if (ship_num >= 0 && Ships[ship_num].wingnum != exclude_wing) {
				msg += "This ";
				msg += entity_type;
				msg += " name can't be used because there is already a ship named ";
				msg += member_name;
				return msg;
			}
		}
	}

	// We don't need to check teams.  "Unknown" is a valid name and also an IFF.

	// Check target priority groups
	for (const auto &ai_tp: Ai_tp_list) {
		if (!stricmp(ai_tp.name, name)) {
			msg += "This ";
			msg += entity_type;
			msg += " name is already being used by a target priority group";
			return msg;
		}
	}

	// Check waypoint lists
	int wl_size = sz2i(Waypoint_lists.size());
	for (int i = 0; i < wl_size; i++) {
		if (i != exclude_waypoint_list && !stricmp(Waypoint_lists[i].get_name(), name)) {
			msg += "This ";
			msg += entity_type;
			msg += " name is already being used by ";
			msg += (exclude_waypoint_list >= 0) ? "another waypoint path" : "a waypoint path";
			return msg;
		}
	}

	// Check jump nodes
	int jn_size = sz2i(Jump_nodes.size());
	for (int i = 0; i < jn_size; i++) {
		if (i != exclude_jump_node && !stricmp(Jump_nodes[i].GetName(), name)) {
			msg += "This ";
			msg += entity_type;
			msg += " name is already being used by ";
			msg += (exclude_jump_node >= 0) ? "another jump node" : "a jump node";
			return msg;
		}
	}

	// Name must not start with '<' (used for invalidated SEXP references)
	if (name[0] == '<') {
		msg += "This ";
		msg += entity_type;
		msg += " name is not allowed to begin with <";
		return msg;
	}

	return "";	// no error
}

bool whole_wing_marked(int wing_num)
{
	const auto& w = Wings[wing_num];
	for (int i = 0; i < w.wave_count; i++) {
		if (!Objects[Ships[w.ship_index[i]].objnum].flags[Object::Object_Flags::Marked]) {
			return false;
		}
	}

	return w.wave_count > 0;
}

SCP_vector<int> marked_objects_to_delete()
{
	SCP_vector<std::pair<int, int>> slots_and_objects;
	for (auto* objp : list_range(&obj_used_list)) {
		if (!objp->flags[Object::Object_Flags::Marked]) {
			continue;
		}

		int slot = -1;
		if ((objp->type == OBJ_SHIP || objp->type == OBJ_START) && Ships[objp->instance].wingnum >= 0) {
			const auto& w = Wings[Ships[objp->instance].wingnum];
			slot = static_cast<int>(std::find(w.ship_index, w.ship_index + w.wave_count, objp->instance) - w.ship_index);
		} else if (objp->type == OBJ_WAYPOINT) {
			slot = find_waypoint_with_instance(objp->instance)->get_index();
		}
		slots_and_objects.emplace_back(slot, OBJ_INDEX(objp));
	}
	std::stable_sort(slots_and_objects.begin(), slots_and_objects.end(),
		[](const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first > b.first; });

	SCP_vector<int> objects;
	for (const auto& entry : slots_and_objects) {
		objects.push_back(entry.second);
	}
	return objects;
}

void editor_free_engine_data()
{
	// models, model instances, and collision trees; done before ship_close() because model_unload() walks Ship_info
	model_free_all();

	// weapon and ship table data, and ship subsystems
	weapon_close();
	ship_close();

	// the editors hold strdup'd media names in every message, including the builtin ones
	for (auto &msg : Messages)
		message_free_media_names(msg);

	mission_parse_close();
	mission_brief_common_close();
	fhash_flush();
	control_config_common_close();
	sexp_shutdown();
	batching_shutdown();

	// the cursors hold bitmaps, so this must happen before the graphics system shuts down
	io::mouse::CursorManager::shutdown();

	if (Cmdline_mod != nullptr)
	{
		delete[] Cmdline_mod;
		Cmdline_mod = nullptr;
	}
}

int load_and_find_campaign_mission(const char *mission_filename)
{
	if (!mission_filename || !mission_filename[0])
		return -1;

	int idx = mission_campaign_find_mission(mission_filename);
	if (idx < 0)
		return -1;

	if (Campaign.missions[idx].flags & CMISSION_FLAG_FRED_LOAD_PENDING)
	{
		read_mission_goal_list(idx);
		Campaign.missions[idx].flags &= ~CMISSION_FLAG_FRED_LOAD_PENDING;
	}

	return idx;
}

// Update AI goal references in every Ai_info entry and every wing.
void ai_update_goal_references(sexp_ref_type type, const char *old_name, const char *new_name)
{
	for (int i = 0; i < MAX_AI_INFO; i++)	// loop through all Ai_info entries
		if (Ai_info[i].shipnum >= 0)			// skip if unused
			ai_update_goal_references(Ai_info[i].goals, type, old_name, new_name);

	for (auto &w : Wings)		// loop through all wings
		if (w.wave_count > 0)		// skip if unpopulated
			ai_update_goal_references(w.ai_goals, type, old_name, new_name);
}

void ai_remove_goal_references(sexp_ref_type type, const char *name)
{
	ai_update_goal_references(type, name, nullptr);
}

bool get_object_bounds(bool marked_only, vec3d* center, float* radius, const std::function<bool(const object*)>& shown)
{
	const auto skipped = [&](const object* objp) {
		return marked_only ? !objp->flags[Object::Object_Flags::Marked] : (shown != nullptr && !shown(objp));
	};

	vec3d mins = ZERO_VECTOR, maxs = ZERO_VECTOR;
	bool found = false;

	for (auto* objp : list_range(&obj_used_list)) {
		if (skipped(objp)) {
			continue;
		}
		if (!found) {
			mins = maxs = objp->pos;
			found = true;
			continue;
		}
		mins.xyz.x = std::min(mins.xyz.x, objp->pos.xyz.x);
		mins.xyz.y = std::min(mins.xyz.y, objp->pos.xyz.y);
		mins.xyz.z = std::min(mins.xyz.z, objp->pos.xyz.z);
		maxs.xyz.x = std::max(maxs.xyz.x, objp->pos.xyz.x);
		maxs.xyz.y = std::max(maxs.xyz.y, objp->pos.xyz.y);
		maxs.xyz.z = std::max(maxs.xyz.z, objp->pos.xyz.z);
	}

	if (!found) {
		return false;
	}

	vm_vec_avg(center, &mins, &maxs);
	*radius = 0.0f;
	for (auto* objp : list_range(&obj_used_list)) {
		if (skipped(objp)) {
			continue;
		}
		*radius = std::max(*radius, vm_vec_dist(center, &objp->pos));
	}

	return true;
}

void object_moved(object* objp)
{
	if (objp->type == OBJ_WAYPOINT) {
		waypoint* wpt = find_waypoint_with_instance(objp->instance);
		Assert(wpt != nullptr);
		wpt->set_pos(&objp->pos);
	}

	if ((objp->type == OBJ_SHIP) || (objp->type == OBJ_START)) {
		// move all docked objects docked to me
		dock_move_docked_objects_to(objp);
	}
}

int marked_objects_moved(int first_objnum)
{
	object* first = nullptr;
	if (first_objnum >= 0 && first_objnum < MAX_OBJECTS && Objects[first_objnum].type != OBJ_NONE &&
		Objects[first_objnum].flags[Object::Object_Flags::Marked]) {
		first = &Objects[first_objnum];
		object_moved(first);
	}

	int count = (first != nullptr) ? 1 : 0;
	for (auto* objp : list_range(&obj_used_list)) {
		if (objp != first && objp->flags[Object::Object_Flags::Marked]) {
			object_moved(objp);
			count++;
		}
	}
	return count;
}
