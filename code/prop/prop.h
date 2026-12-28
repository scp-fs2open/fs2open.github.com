#pragma once

#include "globalincs/pstypes.h"

#include "io/timer.h"
#include "mission/mission_flags.h"
#include "object/object.h"
#include "object/objcollide.h"
#include "parse/sexp.h"
#include "prop/prop_flags.h"
#include "ship/ship.h"

#define MAX_PROP_DETAIL_LEVELS    MAX_SHIP_DETAIL_LEVELS

// in seconds; the timers count milliseconds in an int
constexpr int MAX_PROP_CUE_DELAY = 99999;

typedef struct prop_info {
	SCP_string name;                                            // Prop name
	int category_index;                                         // Index of the category this prop belongs to, -1 if it doesn't belong to any category
	SCP_string pof_file;                                        // Pof filename
	vec3d closeup_pos;                                          // position for camera when using prop in closeup view (eg briefing and techroom)
	float closeup_zoom = 0.5f;                                  // zoom when using prop in closeup view (eg briefing and techroom)
	int model_num = -1;                                         // The model number of the loaded POF
	int num_detail_levels;                                      // Detail levels of the model
	int detail_distance[MAX_PROP_DETAIL_LEVELS];                // distance to change detail levels at
	SCP_unordered_map<int, int> glowpoint_bank_override_map;    // Glow point bank overrides currently unused; values index glowpoint_bank_overrides
	flagset<Prop::Info_Flags> flags;                            // Info flags
	SCP_map<SCP_string, SCP_string> custom_data;                // Custom data for this prop
	SCP_vector<custom_string> custom_strings;                   // Custom strings for this prop
	SCP_vector<texture_replace> replacement_textures;           // Texture replacements for every prop of this class
} prop_info;

typedef struct prop {
	char prop_name[NAME_LENGTH];
	int objnum = -1;
	int prop_info_index;
	int model_instance_num;
	uint create_time;                     // time prop was created, set by gettime()
	fix time_created;
	float alpha_mult;
	SCP_string fred_layer = "Default";
	// glow points
	SCP_deque<bool> glow_point_bank_active;
	flagset<Prop::Prop_Flags> flags;
	int spawn_cue = Locked_sexp_true;
	int spawn_delay = 0;
	int despawn_cue = Locked_sexp_false;
	int despawn_delay = 0;
	TIMESTAMP despawn_timestamp;
	SCP_vector<texture_replace> replacement_textures;
} prop;

typedef struct prop_category {
	SCP_string name;
	color list_color;
} prop_category;

typedef struct parsed_prop {
	char name[NAME_LENGTH];
	int prop_info_index;
	matrix orientation;
	vec3d position;
	flagset<Mission::Parse_Object_Flags> flags;
	SCP_string fred_layer = "Default";
	int spawn_cue = Locked_sexp_true;
	int spawn_delay = 0;
	int despawn_cue = Locked_sexp_false;
	int despawn_delay = 0;
	TIMESTAMP spawn_timestamp;
	int collision_group_id = 0;
	int registry_index = -1;
	SCP_vector<texture_replace> replacement_textures;
} parsed_prop;

// Overall prop status, for reference by sexps and scripts.  This follows the ship registry.
enum class PropStatus {
	// The prop_registry_entry hasn't been initialized yet
	INVALID = 0,

	// A mission prop is waiting for its spawn cue as a parsed prop
	NOT_YET_PRESENT,

	// A prop is currently in-mission, and its objp and propp pointers are valid
	PRESENT,

	// A prop has despawned or vanished; the objp and propp pointers are nullptr
	EXITED
};

struct prop_registry_entry {
	PropStatus status = PropStatus::INVALID;
	char name[NAME_LENGTH] = {0};

	int pprop_num = -1;
	int objnum = -1;
	int propnum = -1;

	prop_registry_entry(const char* _name);

	inline bool has_p_propp() const
	{
		return pprop_num >= 0;
	}
	inline bool has_objp() const
	{
		return objnum >= 0;
	}
	inline bool has_propp() const
	{
		return propnum >= 0;
	}

	parsed_prop* p_propp() const;
	object* objp() const;
	prop* propp() const;
};

extern bool Props_inited;

// Global prop info
extern SCP_vector<prop_info> Prop_info;

// Global prop categories
extern SCP_vector<prop_category> Prop_categories;

// Global prop objects. Vector of optionals so that we can have stable indices
// and still be able to remove props. Deleted props are set to std::nullopt
// so any access should check if the optional has a value first.
// The vector is cleared at the end of each mission, never during.
extern SCP_vector<std::optional<prop>> Props;

extern SCP_vector<prop_registry_entry> Prop_registry;
extern SCP_unordered_map<SCP_string, int, SCP_string_lcase_hash, SCP_string_lcase_equal_to> Prop_registry_map;
extern bool Prop_registry_names_moved;

int prop_registry_get_index(const char* name);
const prop_registry_entry* prop_registry_get(const char* name);
int prop_registry_get_index_of(int propnum);
void prop_registry_rename(int entry_index, const char* new_name, bool erase_old_key);

/**
 * @brief The state of the mission prop a parsed prop describes: EXITED once a prop made later has taken its entry.
 */
PropStatus parsed_prop_status(const parsed_prop& p_prop);

inline int prop_info_size()
{
	return static_cast<int>(Prop_info.size());
}

// Load all props from table
void prop_init();

// Object management
int prop_create(const matrix* orient,
	const vec3d* pos,
	int prop_type,
	const char* name = nullptr,
	int registry_index = -1);
/**
 * @brief Marks a prop as having left the mission, in the frame it leaves.
 */
void prop_cleanup(int propnum);
/**
 * @brief Marks a registry entry as having left the mission and hands its name back, as prop_cleanup does for a prop.
 * @note A client uses it for a mission prop that the server says left before the client joined.
 */
void prop_registry_mark_exited(int entry_index);
void prop_delete(object* obj);
void prop_render(object* obj, model_draw_list* scene);

void props_level_init();

/**
 * @brief Marks every prop's replacement textures to be loaded with the level
 */
void props_page_in();

void props_level_close();

int prop_info_lookup(const char* token);
int prop_name_lookup(const char* name);
prop* prop_id_lookup(int id);

void change_prop_type(int n, int prop_type);

/**
 * @brief Rebuilds a prop's replacement textures from its class's list, then its own
 *
 * @note Call this after changing prop::replacement_textures. It discards replacements set any other way
 *       (for example through the scripting API).
 */
void prop_apply_replacement_textures(prop* propp);

prop_category* prop_get_category(int index);

int prop_check_collision(object* prop_obj, object* other_obj, vec3d* hitpos, collision_info_struct* prop_hit_info);