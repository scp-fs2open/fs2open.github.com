#pragma once

#include "lab/agent/lab_agent_json.h"
#include "lab/dialogs/lab_ui.h"
#include "lab/renderer/lab_cameras.h"
#include "model/animation/modelanimation.h"

class LabManager;
class ship;
class ship_subsys;

// Functions that read the lab and describe it in JSON. They throw LabAgentError if the lab does not show the necessary object.

const LabAgentChoices<LabTurretAimType>& turret_aim_types();

ship& displayed_ship(const LabManager& lab);
SCP_vector<ship_subsys*> get_subsystems(ship& shipp);
OrbitCamera& orbit_camera(const LabManager& lab);

// Returns null for a type that a client cannot start. The engine applies "initial" animations when it makes the ship.
const char* animation_type_name(animation::ModelAnimationTriggerType type);

json_ptr object_to_json(const LabManager& lab);
json_ptr camera_to_json(const LabManager& lab);
json_ptr orientation_to_json(const LabManager& lab);
json_ptr subsystem_to_json(const LabManager& lab, const ship_subsys* subsys, int index);

// "firing" has one value for each bank, or is null
json_ptr banks_to_json(const int* weapons, int num_banks, const bool* firing);

// Adds the model, the banks, the subsystems, the dock points, the bay paths and the animations
void add_ship_info(const LabManager& lab, json_t* result);

const char* renderer_name();
