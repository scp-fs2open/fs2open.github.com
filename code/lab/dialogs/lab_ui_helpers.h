#pragma once

#include "asteroid/asteroid.h"
#include "ship/ship.h"
#include "prop/prop.h"

SCP_map<int, SCP_string> get_docking_point_map(int model_index);

SCP_map<int, SCP_string> get_bay_paths_map(int model_index);

SCP_string get_ship_table_text(ship_info* sip);

SCP_string get_weapon_table_text(weapon_info* wip);

SCP_string get_asteroid_table_text(const asteroid_info* aip);

SCP_string get_prop_table_text(const prop_info* pip);

SCP_string get_mission_source_label(const SCP_string& path, bool packed);

bool graphics_options_changed();
