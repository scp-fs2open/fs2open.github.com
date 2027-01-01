#pragma once
#include "globalincs/globals.h"
#include "mission/missionmessage.h"
#include "ship/anchor_t.h"

#include <ctime>
#include <functional>

class object;

// Default AWACS range applied when the nebula intensity is unset or invalid
constexpr float DEFAULT_NEBULA_RANGE = 3000.0f;

// Smallest meaningful change in an orientation input field (degrees)
constexpr float ORIENT_INPUT_THRESHOLD = 0.01f;

// Field of view (zoom) of the editor viewport. The projection matrix and the g3 view matrix must use the same
// value. If they do not, the labels and the mouse picking do not align with the rendered objects.
constexpr float EDITOR_DEFAULT_FOV = 0.485f;

// Far plane of the projection matrix of the editor viewport
constexpr float EDITOR_DEFAULT_DRAW_DIST = 300000.0f;

// Normalize a degree value into the range [-180, 180]
float normalize_degrees(float deg);

// Voice acting manager
#define INVALID_MESSAGE ((MMessage*)SIZE_MAX) // was originally SIZE_T_MAX but that wasn't available outside fred. May need more research.

enum class PersonaSyncIndex : int {
	Wingman = 0,      // <Wingman Personas>
	NonWingman = 1,   // <Non-Wingman Personas>
	PersonasStart = 2 // indices >= 2 map to specific persona
};

extern char Voice_abbrev_briefing[NAME_LENGTH];
extern char Voice_abbrev_campaign[NAME_LENGTH];
extern char Voice_abbrev_command_briefing[NAME_LENGTH];
extern char Voice_abbrev_debriefing[NAME_LENGTH];
extern char Voice_abbrev_message[NAME_LENGTH];
extern char Voice_abbrev_mission[NAME_LENGTH];
extern bool Voice_no_replace_filenames;
extern SCP_string Voice_script_entry_format;
extern int Voice_export_selection;
extern bool Voice_group_messages;

extern SCP_string Voice_script_default_string;
extern SCP_string Voice_script_instructions_string;

void time_to_mission_info_string(const std::tm* src, char* dest, size_t dest_max_len);

// returns a mission's $Created: or $Modified: date as YYYYMMDD, or -1 if it can't be parsed
int mission_parse_date(const char *date);

// What an autosave records, in an #Autosave Info section before #Mission Info, about the mission file it was made
// from.  The mission parser skips everything before #Mission Info, so the section never becomes part of a mission.
struct mission_autosave_info
{
	bool found = false;             // whether the file has an #Autosave Info section
	SCP_string source_file;         // full path of the mission file, or empty if the mission was untitled
	time_t source_time = 0;         // the mission file's modification time when the autosave was made
	bool unsaved_changes = false;   // whether the mission had changes that had not been saved
};

// the modification time of the mission file at the given full path, or 0 if it can't be found
time_t mission_file_time(const char* pathname);

// whether two full paths name the same mission file
bool mission_paths_match(const char* path1, const char* path2);

// whether an autosave holds changes that were never saved to the given mission file: it was made from that file,
// the file hasn't changed since, and the mission had unsaved changes at the time
bool autosave_has_unsaved_changes(const mission_autosave_info& autosave, const char* pathname);

/**
 * @brief Reads the $Created stamp, and optionally the $Name, of a mission file that may be damaged or need a newer FSO
 *
 * @param[in]  pathname Full path of the mission file
 * @param[out] created  The $Created stamp
 * @param[out] name     The $Name
 * @param[out] autosave The #Autosave Info section, if the file is an autosave
 *
 * @returns false if the file is missing or has no readable name and $Created stamp, which would end the program in
 *  parse_main()
 */
bool read_mission_identity(const char* pathname, SCP_string& created, SCP_string* name = nullptr, mission_autosave_info* autosave = nullptr);

void stuff_special_arrival_anchor_name(char* buf, int iff_index, int restrict_to_players, bool retail_format);

void stuff_special_arrival_anchor_name(char* buf, int anchor_num, bool retail_format);

int anchor_to_target(anchor_t anchor);

// Whether the anchor is a ship that was deleted, which leaves its registry entry with a name in angle brackets
bool anchor_ship_was_deleted(anchor_t anchor);

// Clears the hangar paths of every ship and wing that arrives from or departs to this ship
void clear_anchor_paths(int ship);

void rename_asteroid_target(const char* old_name, const char* new_name);

anchor_t target_to_anchor(int target);

// Points an anchor at a new target and clears the hangar paths picked on the old one.  Returns whether the anchor changed.
bool set_anchor_target(anchor_t& anchor, int& path_mask, int target);

// Rebuild Starting_wings[], Squadron_wings[], TVT_wings[] from their parallel
// name arrays via wing_name_lookup.
void update_custom_wing_indexes();

// The _team variants clear the map first; the _wing variants accumulate into it
// (so callers that build a total across several wings must clear the map themselves).
void generate_ship_usage_list_team(int team, SCP_map<int, int>& usage);
void generate_ship_usage_list_wing(int wing_num, SCP_map<int, int>& usage);
void generate_weaponry_usage_list_team(int team, SCP_map<int, int>& usage);
void generate_weaponry_usage_list_wing(int wing_num, SCP_map<int, int>& usage);

// If Player_start_shipnum no longer refers to a valid player start ship, repoint it to the
// first remaining player start in the mission (or -1 if there are none).  Call this after
// changing a ship to or from an OBJ_START via demotion, deletion, etc.
void ensure_valid_player_start_shipnum();

// Make the given object the sole player start, per single-player semantics: promote it to
// OBJ_START, demote every other player start to OBJ_SHIP, adjust Player_starts to match,
// and repoint Player_start_shipnum.  Returns true if anything changed.
bool set_single_player_start(int objnum);

// Check whether the given name is empty, starts with '<', or conflicts with an existing ship,
// wing, waypoint path, jump node, or target priority group.
// Returns an empty string if the name is valid, otherwise a self-contained reason string
// (e.g. "The name is already being used by a wing").  The exclude parameters prevent matching
// against the entity currently being renamed.
SCP_string check_name_conflict(const char *entity_type, const char *name, int exclude_ship = -1, int exclude_wing = -1, int exclude_waypoint_list = -1, int exclude_jump_node = -1);

// Returns whether the wing has ships and all of them are marked
bool whole_wing_marked(int wing_num);

// Returns the marked objects in the order to delete them in: the ships of a wing and the waypoints of a path from last to
// first, because deleting one renames another that comes after it
SCP_vector<int> marked_objects_to_delete();

// Free the engine data that the editors keep for their whole session.  Call at shutdown, while the graphics
// system is still up, since models own GPU buffers and cursors own bitmaps.
void editor_free_engine_data();

// Call after an object moved. A waypoint updates its waypoint data. A ship or a player start moves the objects
// docked to it, so that they keep their dock positions.
void object_moved(object* objp);

// Calls object_moved() for each marked object, so that their docked partners move with them.
// If first_objnum is a marked object, it goes first. Give the current object here: if a docked
// partner of it is also marked, the object_moved() call of that partner then puts the current
// object back at the same place. With another order, the partner keeps the new value and the
// current object moves to the dock position of the partner.
// Returns the number of marked objects.
int marked_objects_moved(int first_objnum = -1);

// Bounding-box midpoint of the marked objects, or of all objects that shown accepts, and the farthest distance from it;
// false if there are none.
bool get_object_bounds(bool marked_only, vec3d* center, float* radius, const std::function<bool(const object*)>& shown = nullptr);

// Resolve a mission filename to its index in Campaign.missions[], lazy-loading the mission's goal/event name lists from disk if the
// FRED_LOAD_PENDING flag is still set.  Returns -1 if the mission isn't in the campaign.
int load_and_find_campaign_mission(const char *mission_filename);

enum class sexp_ref_type;

// Update AI goal references in every Ai_info entry and every wing.
void ai_update_goal_references(sexp_ref_type type, const char *old_name, const char *new_name);

// Clear AI goals targeting a deleted entity in every Ai_info entry and every wing.
void ai_remove_goal_references(sexp_ref_type type, const char *name);
