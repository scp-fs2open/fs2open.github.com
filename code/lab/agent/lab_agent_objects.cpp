#include "lab/agent/lab_agent_objects.h"

#include "asteroid/asteroid.h"
#include "cfile/cfile.h"
#include "lab/dialogs/lab_ui_helpers.h"
#include "lab/manager/lab_manager.h"
#include "model/model.h"
#include "prop/prop.h"
#include "ship/ship.h"
#include "species_defs/species_defs.h"
#include "weapon/weapon.h"

namespace {

// A model file that does not exist stops the engine, so check the file first
void check_model_file(const SCP_string& filename)
{
	if (!VALID_FNAME(filename)) {
		throw LabAgentError("This class has no model file.");
	}
	if (!cf_exists_full(filename.c_str(), CF_TYPE_MODELS)) {
		throw LabAgentError("The model file '" + filename + "' does not exist.");
	}
}

template <typename T>
SCP_vector<SCP_string> class_names(const SCP_vector<T>& infos)
{
	SCP_vector<SCP_string> names;
	for (const auto& info : infos) {
		names.emplace_back(info.name);
	}
	return names;
}

SCP_vector<SCP_string> ship_names()
{
	return class_names(Ship_info);
}

void describe_ship(int class_index, json_t* entry)
{
	const auto& info = Ship_info[class_index];
	if (SCP_vector_inbounds(Species_info, info.species)) {
		set_string(entry, "species", Species_info[info.species].species_name);
	}
	if (SCP_vector_inbounds(Ship_types, info.class_type)) {
		set_string(entry, "type", Ship_types[info.class_type].name);
	}
}

void load_ship(LabManager& lab, int class_index, const LabAgentArgs& /*args*/)
{
	check_model_file(Ship_info[class_index].pof_file);
	lab.changeDisplayedObject(LabMode::Ship, class_index);
}

SCP_vector<SCP_string> weapon_names()
{
	return class_names(Weapon_info);
}

void describe_weapon(int class_index, json_t* entry)
{
	const auto& info = Weapon_info[class_index];
	const char* type = (info.subtype == WP_MISSILE) ? "secondary" : "primary";
	set_string(entry, "type", info.wi_flags[Weapon::Info_Flags::Beam] ? "beam" : type);
}

void load_weapon(LabManager& lab, int class_index, const LabAgentArgs& args)
{
	const auto& info = Weapon_info[class_index];
	const bool tech_model = args.boolean("tech_model", false);
	if (tech_model) {
		check_model_file(info.tech_model);
	} else if (info.render_type == WRT_POF && !info.wi_flags[Weapon::Info_Flags::Beam]) {
		check_model_file(info.pofbitmap_name);
	}
	lab.ShowingTechModel = tech_model;
	lab.changeDisplayedObject(LabMode::Weapon, class_index);
}

SCP_vector<SCP_string> prop_names()
{
	return class_names(Prop_info);
}

void load_prop(LabManager& lab, int class_index, const LabAgentArgs& /*args*/)
{
	check_model_file(Prop_info[class_index].pof_file);
	lab.changeDisplayedObject(LabMode::Prop, class_index);
}

SCP_vector<SCP_string> asteroid_or_debris_names(bool debris)
{
	auto names = class_names(Asteroid_info);
	for (size_t i = 0; i < names.size(); ++i) {
		if ((Asteroid_info[i].type == ASTEROID_TYPE_DEBRIS) != debris) {
			names[i].clear();
		}
	}
	return names;
}

SCP_vector<SCP_string> asteroid_names()
{
	return asteroid_or_debris_names(false);
}

SCP_vector<SCP_string> debris_names()
{
	return asteroid_or_debris_names(true);
}

void describe_asteroid(int class_index, json_t* entry)
{
	json_ptr subtypes(json_array());
	for (const auto& subtype : Asteroid_info[class_index].subtypes) {
		append_json(subtypes.get(), string_to_json(subtype.type_name));
	}
	set_json(entry, "subtypes", std::move(subtypes));
}

void load_asteroid(LabManager& lab, int class_index, const LabAgentArgs& args)
{
	const auto& subtypes = Asteroid_info[class_index].subtypes;
	LabAgentChoices<int> choices;
	for (const auto& entry : subtypes) {
		choices.emplace_back(entry.type_name.c_str(), sz2i(choices.size()));
	}

	const int subtype = args.choice("subtype", choices, 0);
	if (!SCP_vector_inbounds(subtypes, subtype)) {
		throw LabAgentError("This class has no model.");
	}
	check_model_file(subtypes[subtype].pof_filename);
	lab.changeDisplayedObject(LabMode::Asteroid, class_index, subtype);
}

SCP_string asteroid_table_text(int class_index)
{
	return get_asteroid_table_text(&Asteroid_info[class_index]);
}

} // namespace

const SCP_vector<LabAgentObjectType>& lab_agent_object_types()
{
	static const SCP_vector<LabAgentObjectType> types = {
		{"ship", "ships", LabMode::Ship, nullptr, ship_names, describe_ship, load_ship,
			[](int class_index) { return get_ship_table_text(&Ship_info[class_index]); }},
		{"weapon", "weapons", LabMode::Weapon, "tech_model", weapon_names, describe_weapon, load_weapon,
			[](int class_index) { return get_weapon_table_text(&Weapon_info[class_index]); }},
		{"prop", "props", LabMode::Prop, nullptr, prop_names, nullptr, load_prop,
			[](int class_index) { return get_prop_table_text(&Prop_info[class_index]); }},
		{"asteroid", "asteroids", LabMode::Asteroid, "subtype", asteroid_names, describe_asteroid, load_asteroid, asteroid_table_text},
		{"debris", "debris", LabMode::Asteroid, nullptr, debris_names, nullptr, load_asteroid, asteroid_table_text},
	};
	return types;
}

const LabAgentObjectType* displayed_object_type(const LabManager& lab)
{
	for (const auto& type : lab_agent_object_types()) {
		// Asteroids and debris have the same lab mode, but only one of them has a name at this position
		if (type.mode == lab.CurrentMode && !type.names()[lab.CurrentClass].empty()) {
			return &type;
		}
	}
	return nullptr;
}

bool contains_text(const SCP_string& text, const SCP_string& part)
{
	SCP_string lower_text = text;
	SCP_string lower_part = part;
	SCP_tolower(lower_text);
	SCP_tolower(lower_part);
	return lower_text.find(lower_part) != SCP_string::npos;
}

int find_name(const char* kind, const SCP_vector<SCP_string>& names, const SCP_string& name)
{
	constexpr size_t MAX_SIMILAR_NAMES = 10;
	SCP_vector<SCP_string> similar;

	for (size_t i = 0; i < names.size(); ++i) {
		if (names[i].empty() || name.empty()) {
			continue;
		}
		if (lcase_equal(names[i], name)) {
			return sz2i(i);
		}
		if (similar.size() < MAX_SIMILAR_NAMES && (contains_text(names[i], name) || contains_text(name, names[i]))) {
			similar.push_back("'" + names[i] + "'");
		}
	}

	throw LabAgentError("The " + SCP_string(kind) + " '" + name + "' does not exist. " +
		(similar.empty() ? "Use the command 'list' to find the names." : "Similar names: " + join_names(similar) + "."));
}

int find_ship_class(const SCP_string& name)
{
	return find_name("ship", ship_names(), name);
}

int find_weapon_class(const SCP_string& name)
{
	return find_name("weapon", weapon_names(), name);
}

int load_ship_model(int ship_class)
{
	auto& info = Ship_info[ship_class];
	if (info.model_num < 0) {
		check_model_file(info.pof_file);
		info.model_num = model_load(info.pof_file, &info);
	}
	return info.model_num;
}
