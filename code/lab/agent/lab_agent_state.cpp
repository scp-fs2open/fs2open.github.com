#include "lab/agent/lab_agent_state.h"

#include "asteroid/asteroid.h"
#include "graphics/2d.h"
#include "lab/agent/lab_agent_objects.h"
#include "lab/dialogs/lab_ui_helpers.h"
#include "lab/manager/lab_manager.h"
#include "math/floating.h"
#include "model/model.h"
#include "object/object.h"
#include "ship/ship.h"
#include "weapon/weapon.h"

#include <cmath>

namespace {

json_ptr names_to_json(const SCP_map<int, SCP_string>& names)
{
	json_ptr result(json_array());
	for (const auto& entry : names) {
		append_json(result.get(), string_to_json(entry.second));
	}
	return result;
}

json_ptr animations_to_json(const ship_info& info)
{
	json_ptr result(json_array());
	for (const auto& trigger : info.animations.getRegisteredTriggers()) {
		const char* type = animation_type_name(trigger.type);
		if (type == nullptr) {
			continue;
		}
		json_ptr entry(json_object());
		set_string(entry.get(), "type", type);
		set_string(entry.get(), "name", trigger.name);
		if (trigger.subtype != animation::ModelAnimationSet::SUBTYPE_DEFAULT) {
			set_integer(entry.get(), "subtype", trigger.subtype);
		}
		append_json(result.get(), std::move(entry));
	}
	return result;
}

} // namespace

const LabAgentChoices<LabTurretAimType>& turret_aim_types()
{
	static const LabAgentChoices<LabTurretAimType> types = {
		{"random", LabTurretAimType::RANDOM},
		{"forward", LabTurretAimType::UVEC},
		{"initial", LabTurretAimType::INITIAL},
	};
	return types;
}

ship& displayed_ship(const LabManager& lab)
{
	if (!lab.isSafeForShips()) {
		throw LabAgentError("This command needs a displayed ship. Use the command 'load' with the type 'ship'.");
	}
	return Ships[Objects[lab.CurrentObject].instance];
}

SCP_vector<ship_subsys*> get_subsystems(ship& shipp)
{
	SCP_vector<ship_subsys*> result;
	for (auto* subsys = GET_FIRST(&shipp.subsys_list); subsys != END_OF_LIST(&shipp.subsys_list); subsys = GET_NEXT(subsys)) {
		result.push_back(subsys);
	}
	return result;
}

OrbitCamera& orbit_camera(const LabManager& lab)
{
	auto* camera = dynamic_cast<OrbitCamera*>(lab.Renderer->getCurrentCamera().get());
	if (camera == nullptr) {
		throw LabAgentError("The lab does not use the orbit camera.");
	}
	return *camera;
}

const char* animation_type_name(animation::ModelAnimationTriggerType type)
{
	const auto it = animation::Animation_types.find(type);
	if (it == animation::Animation_types.end() || type == animation::ModelAnimationTriggerType::Initial) {
		return nullptr;
	}
	return it->second.first;
}

json_ptr object_to_json(const LabManager& lab)
{
	json_ptr result(json_object());
	const auto* type = displayed_object_type(lab);
	set_string(result.get(), "type", type != nullptr ? type->name : "none");
	if (type == nullptr) {
		return result;
	}

	set_string(result.get(), "name", type->names()[lab.CurrentClass]);
	if (lab.CurrentMode == LabMode::Asteroid) {
		const auto& subtypes = Asteroid_info[lab.CurrentClass].subtypes;
		if (SCP_vector_inbounds(subtypes, lab.CurrentSubtype)) {
			set_string(result.get(), "subtype", subtypes[lab.CurrentSubtype].type_name);
		}
	}
	if (!lab.ModelFilename.empty()) {
		set_string(result.get(), "model_file", lab.ModelFilename);
	}

	// The object is gone after the end of its explosion or its lifetime
	const bool exists = lab.isSafeForShips() || lab.isSafeForProps() || lab.isSafeForWeapons() || lab.isSafeForAsteroids() ||
		(lab.CurrentObject >= 0 && Objects[lab.CurrentObject].type == OBJ_RAW_POF);
	set_bool(result.get(), "exists", exists);
	if (exists) {
		set_number(result.get(), "radius", Objects[lab.CurrentObject].radius);
	}
	return result;
}

// The camera uses a polar angle from +Y and an angle from +X. Clients use the elevation above the horizon,
// and the azimuth from the front (+Z) to the right side (+X) of the object.
json_ptr camera_to_json(const LabManager& lab)
{
	const auto& camera = orbit_camera(lab);

	json_ptr result(json_object());
	set_number(result.get(), "azimuth", std::remainder(90.0f - fl_degrees(camera.getTheta()), 360.0f));
	set_number(result.get(), "elevation", 90.0f - fl_degrees(camera.getPhi()));
	set_number(result.get(), "distance", camera.getCameraDistance());
	set_json(result.get(), "offset", vector_to_json(camera.getPanOffset()));
	return result;
}

json_ptr orientation_to_json(const LabManager& lab)
{
	angles current;
	vm_extract_angles_matrix_alternate(&current, &lab.CurrentOrientation);

	json_ptr result(json_object());
	set_number(result.get(), "pitch", fl_degrees(current.p));
	set_number(result.get(), "bank", fl_degrees(current.b));
	set_number(result.get(), "heading", fl_degrees(current.h));
	return result;
}

json_ptr banks_to_json(const int* weapons, int num_banks, const bool* firing)
{
	json_ptr result(json_array());
	for (int i = 0; i < num_banks; ++i) {
		json_ptr bank(json_object());
		set_integer(bank.get(), "bank", i);
		set_string(bank.get(), "weapon", SCP_vector_inbounds(Weapon_info, weapons[i]) ? Weapon_info[weapons[i]].name : "");
		if (firing != nullptr) {
			set_bool(bank.get(), "firing", firing[i]);
		}
		append_json(result.get(), std::move(bank));
	}
	return result;
}

json_ptr subsystem_to_json(const LabManager& lab, const ship_subsys* subsys, int index)
{
	const auto* info = subsys->system_info;

	json_ptr result(json_object());
	set_integer(result.get(), "index", index);
	set_string(result.get(), "name", strlen(subsys->sub_name) > 0 ? subsys->sub_name : info->name);
	set_string(result.get(), "submodel", info->subobj_name);
	set_string(result.get(), "type", Subsystem_types[info->type]);
	set_bool(result.get(), "destroyed", subsys->max_hits > 0.0f && subsys->current_hits <= 0.0f);
	if (info->type != SUBSYSTEM_TURRET) {
		return result;
	}

	const auto& weapons = subsys->weapons;
	set_json(result.get(), "primary_banks", banks_to_json(weapons.primary_bank_weapons, weapons.num_primary_banks, nullptr));
	set_json(result.get(), "secondary_banks", banks_to_json(weapons.secondary_bank_weapons, weapons.num_secondary_banks, nullptr));

	set_bool(result.get(), "firing", false);
	for (const auto& [turret, aim, fire] : lab.FireTurrets) {
		if (turret != subsys) {
			continue;
		}
		set_bool(result.get(), "firing", fire);
		for (const auto& [name, type] : turret_aim_types()) {
			if (type == aim) {
				set_string(result.get(), "aim", name);
			}
		}
	}
	return result;
}

void add_ship_info(const LabManager& lab, json_t* result)
{
	auto& shipp = displayed_ship(lab);
	const auto& sip = Ship_info[shipp.ship_info_index];
	const auto* pm = model_get(sip.model_num);

	json_ptr model(json_object());
	set_integer(model.get(), "pof_version", pm->version);
	set_integer(model.get(), "textures", pm->n_textures);
	set_integer(model.get(), "detail_levels", pm->n_detail_levels);
	set_json(model.get(), "min", vector_to_json(pm->mins));
	set_json(model.get(), "max", vector_to_json(pm->maxs));
	set_string(model.get(), "target_file", sip.pof_file_hud);
	set_string(model.get(), "techroom_file", sip.pof_file_tech);
	set_string(model.get(), "cockpit_file", sip.cockpit_pof_file);
	set_json(result, "model", std::move(model));

	const auto& weapons = shipp.weapons;
	set_json(result, "primary_banks", banks_to_json(weapons.primary_bank_weapons, weapons.num_primary_banks, lab.FirePrimaries.data()));
	set_json(result, "secondary_banks",
		banks_to_json(weapons.secondary_bank_weapons, weapons.num_secondary_banks, lab.FireSecondaries.data()));

	json_ptr subsystems(json_array());
	int index = 0;
	for (const auto* subsys : get_subsystems(shipp)) {
		append_json(subsystems.get(), subsystem_to_json(lab, subsys, index++));
	}
	set_json(result, "subsystems", std::move(subsystems));

	set_json(result, "dock_points", names_to_json(get_docking_point_map(sip.model_num)));
	set_json(result, "bay_paths", names_to_json(get_bay_paths_map(sip.model_num)));
	set_json(result, "animations", animations_to_json(sip));
}

const char* renderer_name()
{
	switch (gr_screen.mode) {
	case GraphicsAPI::OpenGL:
		return "opengl";
	case GraphicsAPI::Vulkan:
		return "vulkan";
	default:
		return "stub";
	}
}
