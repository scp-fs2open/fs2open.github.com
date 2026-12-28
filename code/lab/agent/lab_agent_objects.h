#pragma once

#include "lab/agent/lab_agent_json.h"
#include "lab/labv2.h"

class LabManager;

/**
 * One type of object that the lab can show. The commands use this description, so they need no special case for a type.
 */
struct LabAgentObjectType {
	const char* name;
	// The kind for the command "list"
	const char* plural;
	LabMode mode;
	// An argument of "load" that only this type has, or null
	const char* load_argument;

	// The names of all classes. The position is the class index. A name is empty if the class has a different type.
	SCP_vector<SCP_string> (*names)();
	// Adds more information about a class to its entry in the list. Can be null.
	void (*describe)(int class_index, json_t* entry);
	void (*load)(LabManager& lab, int class_index, const LabAgentArgs& args);
	SCP_string (*table_text)(int class_index);
};

const SCP_vector<LabAgentObjectType>& lab_agent_object_types();

// Returns null if the lab shows no object
const LabAgentObjectType* displayed_object_type(const LabManager& lab);

// Returns the index of a name. If the name does not exist, throws an error that gives similar names.
int find_name(const char* kind, const SCP_vector<SCP_string>& names, const SCP_string& name);

bool contains_text(const SCP_string& text, const SCP_string& part);

int find_ship_class(const SCP_string& name);
int find_weapon_class(const SCP_string& name);

// Loads the model of a ship class if necessary, and returns its number
int load_ship_model(int ship_class);
