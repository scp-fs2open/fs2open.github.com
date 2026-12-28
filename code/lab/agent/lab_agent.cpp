#include "lab/agent/lab_agent.h"

#include "asteroid/asteroid.h"
#include "cfile/cfile.h"
#include "gamesequence/gamesequence.h"
#include "graphics/2d.h"
#include "lab/agent/lab_agent_settings.h"
#include "lab/agent/lab_agent_socket.h"
#include "lab/dialogs/lab_ui_helpers.h"
#include "lab/manager/lab_manager.h"
#include "mission/missionload.h"
#include "model/model.h"
#include "object/objectdock.h"
#include "osapi/osapi.h"
#include "prop/prop.h"
#include "ship/ship.h"
#include "ship/shiphit.h"
#include "species_defs/species_defs.h"
#include "tracing/ProfilerOverlay.h"
#include "weapon/beam.h"
#include "weapon/weapon.h"

#include <cerrno>
#include <chrono>
#include <cmath>

extern float Framerate;

namespace {

constexpr int MAX_WAIT_FRAMES = 100000;
// A client waits longer than this for a reply. See COMMAND_TIMEOUT in scripts/lab_agent.py.
constexpr float MAX_WAIT_SECONDS = 240.0f;
constexpr int DEFAULT_SETTLE_FRAMES = 5;

// ------------------------------------------------------------------------------------------------
// Arguments

/**
 * The arguments of one command. All functions throw LabAgentError if an argument is not correct.
 */
class Args {
  public:
	explicit Args(json_t* object) : m_object(object) {}

	bool has(const char* name) const { return json_object_get(m_object, name) != nullptr; }

	json_t* object(const char* name) const
	{
		json_t* object = required(name);
		if (!json_is_object(object)) {
			fail(name, "an object");
		}
		return object;
	}

	SCP_string string(const char* name) const
	{
		const json_t* value = required(name);
		if (!json_is_string(value)) {
			fail(name, "a string");
		}
		return json_string_value(value);
	}
	SCP_string string(const char* name, const SCP_string& default_value) const { return has(name) ? string(name) : default_value; }

	bool boolean(const char* name, bool default_value) const
	{
		if (!has(name)) {
			return default_value;
		}
		const json_t* value = required(name);
		if (!json_is_boolean(value)) {
			fail(name, "true or false");
		}
		return json_is_true(value);
	}

	int integer(const char* name, int min, int max) const
	{
		const json_t* value = required(name);
		if (!json_is_integer(value) || json_integer_value(value) < min || json_integer_value(value) > max) {
			fail(name, ("an integer from " + std::to_string(min) + " to " + std::to_string(max)).c_str());
		}
		return static_cast<int>(json_integer_value(value));
	}
	int integer(const char* name, int min, int max, int default_value) const { return has(name) ? integer(name, min, max) : default_value; }

	float number(const char* name) const
	{
		const json_t* value = required(name);
		if (!json_is_number(value)) {
			fail(name, "a number");
		}
		return static_cast<float>(json_number_value(value));
	}
	float number(const char* name, float default_value) const { return has(name) ? number(name) : default_value; }

	vec3d vector(const char* name) const
	{
		const json_t* value = required(name);
		vec3d result = vmd_zero_vector;
		bool correct = json_is_array(value) && json_array_size(value) == 3;
		for (size_t i = 0; correct && i < 3; ++i) {
			const json_t* element = json_array_get(value, i);
			correct = json_is_number(element);
			result.a1d[i] = static_cast<float>(json_number_value(element));
		}
		if (!correct) {
			fail(name, "an array of three numbers");
		}
		return result;
	}

	// Returns the position of the value in the list of permitted values
	size_t choice(const char* name, const SCP_vector<SCP_string>& choices) const
	{
		const auto value = string(name);
		SCP_string all;
		for (size_t i = 0; i < choices.size(); ++i) {
			if (lcase_equal(choices[i], value)) {
				return i;
			}
			all += (i == 0 ? "" : ", ") + choices[i];
		}
		fail(name, ("one of these strings: " + all).c_str());
	}

  private:
	json_t* required(const char* name) const
	{
		json_t* value = json_object_get(m_object, name);
		if (value == nullptr) {
			throw LabAgentError("The argument '" + SCP_string(name) + "' is necessary.");
		}
		return value;
	}

	[[noreturn]] static void fail(const char* name, const char* expected)
	{
		throw LabAgentError("The argument '" + SCP_string(name) + "' must be " + expected + ".");
	}

	json_t* m_object;
};

// ------------------------------------------------------------------------------------------------
// JSON and name helpers

void set_string(json_t* object, const char* name, const SCP_string& value)
{
	json_object_set_new(object, name, lab_agent_json_string(value));
}

void set_number(json_t* object, const char* name, float value)
{
	json_object_set_new(object, name, std::isfinite(value) ? json_real(value) : json_null());
}

json_t* vector_to_json(const vec3d& vector)
{
	json_t* result = json_array();
	for (const float value : vector.a1d) {
		json_array_append_new(result, json_real(value));
	}
	return result;
}

bool contains(const SCP_string& text, const SCP_string& part)
{
	SCP_string lower_text = text;
	SCP_string lower_part = part;
	SCP_tolower(lower_text);
	SCP_tolower(lower_part);
	return lower_text.find(lower_part) != SCP_string::npos;
}

// Returns the index of a name. If the name does not exist, throws an error that gives similar names.
int find_name(const char* kind, const SCP_vector<SCP_string>& names, const SCP_string& name)
{
	SCP_string similar;
	int num_similar = 0;

	for (size_t i = 0; i < names.size(); ++i) {
		if (lcase_equal(names[i], name)) {
			return sz2i(i);
		}
		if (num_similar < 10 && !name.empty() && !names[i].empty() && (contains(names[i], name) || contains(name, names[i]))) {
			similar += (num_similar == 0 ? "'" : ", '") + names[i] + "'";
			++num_similar;
		}
	}

	SCP_string message = "The " + SCP_string(kind) + " '" + name + "' does not exist.";
	if (num_similar > 0) {
		message += " Similar names: " + similar + ".";
	} else {
		message += " Use the command 'list' to find the names.";
	}
	throw LabAgentError(message);
}

SCP_vector<SCP_string> ship_names()
{
	SCP_vector<SCP_string> names;
	for (const auto& info : Ship_info) {
		names.emplace_back(info.name);
	}
	return names;
}

SCP_vector<SCP_string> weapon_names()
{
	SCP_vector<SCP_string> names;
	for (const auto& info : Weapon_info) {
		names.emplace_back(info.name);
	}
	return names;
}

SCP_vector<SCP_string> prop_names()
{
	SCP_vector<SCP_string> names;
	for (const auto& info : Prop_info) {
		names.push_back(info.name);
	}
	return names;
}

// The names of the other type stay empty, so that the position in the list is the index in Asteroid_info
SCP_vector<SCP_string> asteroid_names(bool debris)
{
	SCP_vector<SCP_string> names;
	for (const auto& info : Asteroid_info) {
		names.emplace_back((info.type == ASTEROID_TYPE_DEBRIS) == debris ? info.name : "");
	}
	return names;
}

SCP_vector<SCP_string> background_names()
{
	SCP_vector<SCP_string> missions;
	cf_get_file_list(missions, CF_TYPE_MISSIONS, NOX("*.fs2"));

	SCP_vector<SCP_string> names = {LAB_MISSION_NONE_STRING};
	for (const auto& mission : missions) {
		if (!mission_is_ignored(mission.c_str())) {
			names.push_back(mission);
		}
	}
	std::sort(names.begin() + 1, names.end());
	return names;
}

SCP_vector<SCP_string> map_values(const SCP_map<int, SCP_string>& map)
{
	SCP_vector<SCP_string> values;
	for (const auto& entry : map) {
		values.push_back(entry.second);
	}
	return values;
}

// Unlike the cfile functions, this uses a relative path from the current directory. Portable mode gives such paths.
bool file_exists(const SCP_string& path)
{
	FILE* file = fopen(path.c_str(), "rb");
	if (file == nullptr) {
		return false;
	}
	fclose(file);
	return true;
}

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

int load_ship_model(int ship_class)
{
	auto& info = Ship_info[ship_class];
	if (info.model_num < 0) {
		check_model_file(info.pof_file);
		info.model_num = model_load(info.pof_file, &info);
	}
	return info.model_num;
}

// ------------------------------------------------------------------------------------------------
// The displayed object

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

ship_subsys* get_subsystem(ship& shipp, const Args& args, bool turret)
{
	const auto subsystems = get_subsystems(shipp);
	if (subsystems.empty()) {
		throw LabAgentError("This ship has no subsystems.");
	}
	auto* subsys = subsystems[args.integer("subsystem", 0, sz2i(subsystems.size()) - 1)];
	if (turret && subsys->system_info->type != SUBSYSTEM_TURRET) {
		throw LabAgentError("This subsystem is not a turret. Use the command 'info' to find the turrets.");
	}
	return subsys;
}

// Returns null for a type that a client cannot start. The engine applies "initial" animations when it makes the ship.
const char* animation_type_name(animation::ModelAnimationTriggerType type)
{
	const auto it = animation::Animation_types.find(type);
	if (it == animation::Animation_types.end() || type == animation::ModelAnimationTriggerType::Initial) {
		return nullptr;
	}
	return it->second.first;
}

SCP_string weapon_name(int weapon_class)
{
	return SCP_vector_inbounds(Weapon_info, weapon_class) ? SCP_string(Weapon_info[weapon_class].name) : SCP_string();
}

json_t* banks_to_json(const int* weapons, int num_banks, const bool* firing)
{
	json_t* result = json_array();
	for (int i = 0; i < num_banks; ++i) {
		json_t* bank = json_object();
		json_object_set_new(bank, "bank", json_integer(i));
		set_string(bank, "weapon", weapon_name(weapons[i]));
		if (firing != nullptr) {
			json_object_set_new(bank, "firing", json_boolean(firing[i]));
		}
		json_array_append_new(result, bank);
	}
	return result;
}

json_t* map_to_json(const SCP_map<int, SCP_string>& map)
{
	json_t* result = json_array();
	for (const auto& entry : map) {
		json_array_append_new(result, lab_agent_json_string(entry.second));
	}
	return result;
}

const SCP_vector<SCP_string>& aim_names()
{
	// The same sequence as LabTurretAimType
	static const SCP_vector<SCP_string> names = {"random", "forward", "initial"};
	return names;
}

json_t* subsystem_to_json(const LabManager& lab, const ship_subsys* subsys, int index)
{
	const auto* info = subsys->system_info;

	json_t* result = json_object();
	json_object_set_new(result, "index", json_integer(index));
	set_string(result, "name", strlen(subsys->sub_name) > 0 ? subsys->sub_name : info->name);
	set_string(result, "submodel", info->subobj_name);
	set_string(result, "type", Subsystem_types[info->type]);
	json_object_set_new(result, "destroyed", json_boolean(subsys->max_hits > 0.0f && subsys->current_hits <= 0.0f));

	if (info->type == SUBSYSTEM_TURRET) {
		const auto& weapons = subsys->weapons;
		json_object_set_new(result, "primary_banks", banks_to_json(weapons.primary_bank_weapons, weapons.num_primary_banks, nullptr));
		json_object_set_new(result, "secondary_banks", banks_to_json(weapons.secondary_bank_weapons, weapons.num_secondary_banks, nullptr));

		bool firing = false;
		for (const auto& [turret, aim, fire] : lab.FireTurrets) {
			if (turret == subsys) {
				firing = fire;
				set_string(result, "aim", aim_names()[static_cast<size_t>(aim)]);
			}
		}
		json_object_set_new(result, "firing", json_boolean(firing));
	}
	return result;
}

const char* mode_name(LabMode mode)
{
	switch (mode) {
	case LabMode::Asteroid:
		return "asteroid";
	case LabMode::Ship:
		return "ship";
	case LabMode::Weapon:
		return "weapon";
	case LabMode::Prop:
		return "prop";
	case LabMode::None:
		break;
	}
	return "none";
}

json_t* object_to_json(const LabManager& lab)
{
	json_t* result = json_object();
	SCP_string type = mode_name(lab.CurrentMode);
	SCP_string name;

	switch (lab.CurrentMode) {
	case LabMode::Ship:
		name = Ship_info[lab.CurrentClass].name;
		break;
	case LabMode::Weapon:
		name = Weapon_info[lab.CurrentClass].name;
		break;
	case LabMode::Prop:
		name = Prop_info[lab.CurrentClass].name;
		break;
	case LabMode::Asteroid: {
		const auto& info = Asteroid_info[lab.CurrentClass];
		name = info.name;
		if (info.type == ASTEROID_TYPE_DEBRIS) {
			type = "debris";
		} else if (SCP_vector_inbounds(info.subtypes, lab.CurrentSubtype)) {
			set_string(result, "subtype", info.subtypes[lab.CurrentSubtype].type_name);
		}
		break;
	}
	case LabMode::None:
		break;
	}

	set_string(result, "type", type);
	if (lab.CurrentMode == LabMode::None) {
		return result;
	}

	set_string(result, "name", name);
	if (!lab.ModelFilename.empty()) {
		set_string(result, "model_file", lab.ModelFilename);
	}

	// The object is gone after the end of its explosion or its lifetime
	const bool exists = lab.isSafeForShips() || lab.isSafeForProps() || lab.isSafeForWeapons() || lab.isSafeForAsteroids() ||
		(lab.CurrentObject >= 0 && Objects[lab.CurrentObject].type == OBJ_RAW_POF);
	json_object_set_new(result, "exists", json_boolean(exists));
	if (exists) {
		set_number(result, "radius", Objects[lab.CurrentObject].radius);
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

float to_degrees(float radians)
{
	return radians * (180.0f / PI);
}

float to_radians(float degrees)
{
	return degrees * (PI / 180.0f);
}

// The camera uses a polar angle from +Y and an angle from +X. Clients use the elevation above the horizon,
// and the azimuth from the front (+Z) to the right side (+X) of the object.
json_t* camera_to_json(const LabManager& lab)
{
	const auto& camera = orbit_camera(lab);

	json_t* result = json_object();
	set_number(result, "azimuth", std::remainder(90.0f - to_degrees(camera.getTheta()), 360.0f));
	set_number(result, "elevation", 90.0f - to_degrees(camera.getPhi()));
	set_number(result, "distance", camera.getCameraDistance());
	json_object_set_new(result, "offset", vector_to_json(camera.getPanOffset()));
	return result;
}

json_t* orientation_to_json(const LabManager& lab)
{
	angles current;
	vm_extract_angles_matrix_alternate(&current, &lab.CurrentOrientation);

	json_t* result = json_object();
	set_number(result, "pitch", to_degrees(current.p));
	set_number(result, "bank", to_degrees(current.b));
	set_number(result, "heading", to_degrees(current.h));
	return result;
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

} // namespace

// ------------------------------------------------------------------------------------------------
// The agent

struct LabAgent::Impl {
	struct ArgumentInfo {
		const char* name;
		const char* description;
	};

	struct Command {
		const char* name;
		const char* description;
		SCP_vector<ArgumentInfo> arguments;
		// Returns the result, or null if the reply comes in a later frame
		json_t* (*execute)(Impl& agent, LabManager& lab, const Args& args);
	};

	struct Request {
		int client;
		SCP_string text;
	};

	// A command that needs more than one frame. No other command starts before it is complete.
	struct Pending {
		int client = 0;
		json_ptr id;
		int frames_left = 0;
		std::chrono::steady_clock::time_point start_time = std::chrono::steady_clock::now();
		std::optional<float> seconds;
		int frames_done = 0;

		// For a screenshot
		SCP_string screenshot;
		bool screenshot_requested = false;
		bool restore_ui = false;
	};

	explicit Impl(uint16_t port) : socket(port) {}

	LabAgentSocket socket;
	SCP_deque<Request> requests;
	std::optional<Pending> pending;
	std::unique_ptr<LabAgentSettings> settings;
	int screenshot_number = 0;

	static const SCP_vector<Command>& commands();

	void executeRequest(LabManager& lab, const Request& request);
	bool updatePending(LabManager& lab);
	void reply(int client, json_t* id, json_t* result);
	void replyError(int client, json_t* id, const SCP_string& message);

	static json_t* help(Impl& agent, LabManager& lab, const Args& args);
	static json_t* state(Impl& agent, LabManager& lab, const Args& args);
	static json_t* list(Impl& agent, LabManager& lab, const Args& args);
	static json_t* load(Impl& agent, LabManager& lab, const Args& args);
	static json_t* info(Impl& agent, LabManager& lab, const Args& args);
	static json_t* background(Impl& agent, LabManager& lab, const Args& args);
	static json_t* camera(Impl& agent, LabManager& lab, const Args& args);
	static json_t* orientation(Impl& agent, LabManager& lab, const Args& args);
	static json_t* set(Impl& agent, LabManager& lab, const Args& args);
	static json_t* reset(Impl& agent, LabManager& lab, const Args& args);
	static json_t* fire(Impl& agent, LabManager& lab, const Args& args);
	static json_t* setWeapon(Impl& agent, LabManager& lab, const Args& args);
	static json_t* animation(Impl& agent, LabManager& lab, const Args& args);
	static json_t* destroy(Impl& agent, LabManager& lab, const Args& args);
	static json_t* dockTest(Impl& agent, LabManager& lab, const Args& args);
	static json_t* bayTest(Impl& agent, LabManager& lab, const Args& args);
	static json_t* wait(Impl& agent, LabManager& lab, const Args& args);
	static json_t* screenshot(Impl& agent, LabManager& lab, const Args& args);
	static json_t* quit(Impl& agent, LabManager& lab, const Args& args);
};

LabAgent::LabAgent(uint16_t port) : m_impl(new Impl(port)) {}

LabAgent::~LabAgent()
{
	// The lab can close before a screenshot is complete
	tracing::profiler_overlay_set_hidden(false);
}

const SCP_vector<LabAgent::Impl::Command>& LabAgent::Impl::commands()
{
	static const SCP_vector<Command> list = {
		{"help", "Describes all commands.", {}, &Impl::help},
		{"state", "Gives the displayed object, the background, the camera, the orientation, the settings and the frame rate.", {},
			&Impl::state},
		{"list", "Gives the names that other commands use.",
			{{"kind", "ships, weapons, props, asteroids, debris, backgrounds or settings"},
				{"filter", "optional string: give only the names that contain this text"},
				{"limit", "optional integer: maximum number of entries, default 200"}},
			&Impl::list},
		{"load", "Shows a new object. This resets the orientation, the camera offset and the camera distance.",
			{{"type", "ship, weapon, prop, asteroid or debris"},
				{"name", "string: the class name"},
				{"subtype", "optional string: the asteroid subtype, default is the first"},
				{"tech_model", "optional bool: show the tech model of a weapon"}},
			&Impl::load},
		{"info", "Gives details of the displayed object. For a ship: subsystems, weapon banks, dock points, bay paths and animations.",
			{{"table", "optional bool: include the table text"}}, &Impl::info},
		{"background", "Loads the background of a mission. 'None' removes the background. Without a background, objects have no lighting.",
			{{"name", "string: the mission file without its extension, or 'None'"}}, &Impl::background},
		{"camera", "Moves the camera. The camera always looks at the object. All arguments are optional.",
			{{"view", "front, back, top, bottom, left or right: show this side and fit the object to the screen"},
				{"azimuth", "degrees: 0 shows the front, 90 shows the right side"},
				{"elevation", "degrees from -89.4 to 89.4: 90 is above the object"},
				{"distance", "meters from the object"},
				{"offset", "[x, y, z] in meters: moves the point that the camera looks at"}},
			&Impl::camera},
		{"orientation", "Turns the object. An angle that is not given does not change.",
			{{"pitch", "degrees from -90 to 90"}, {"bank", "degrees"}, {"heading", "degrees"}}, &Impl::orientation},
		{"set", "Changes settings. If one value is not correct, nothing changes. Use 'list' with the kind 'settings' to see all settings.",
			{{"settings", "object: setting names and their new values"}}, &Impl::set},
		{"reset", "Sets the camera and the settings to the values that they have directly after the current object and background load. Does not change the volumetric settings.", {}, &Impl::reset},
		{"fire", "Starts or stops a weapon bank or a turret of the displayed ship. A bank continues to fire until you stop it.",
			{{"group", "primary, secondary or turret"},
				{"bank", "integer: the bank, for primary and secondary. Without it, all banks"},
				{"subsystem", "integer: the subsystem index of the turret, from 'info'"},
				{"aim", "optional, for a turret: random, forward or initial. Default is forward"},
				{"on", "optional bool: false stops the weapon, default true"}},
			&Impl::fire},
		{"set_weapon", "Puts a different weapon into a bank of the displayed ship or of one of its turrets.",
			{{"group", "primary or secondary"},
				{"bank", "integer: the bank"},
				{"weapon", "string: the weapon name"},
				{"subsystem", "optional integer: the subsystem index of a turret, from 'info'"}},
			&Impl::setWeapon},
		{"animation", "Starts an animation of the displayed ship.",
			{{"type", "string: the animation type, from 'info'"},
				{"name", "optional string: the animation name, from 'info'"},
				{"subtype", "optional integer: the subtype, from 'info'"},
				{"reverse", "optional bool: play in the opposite direction"}},
			&Impl::animation},
		{"destroy", "Destroys the displayed ship, asteroid or debris object, or one subsystem of the ship. Use 'load' to show the object again.",
			{{"subsystem", "optional integer: destroy only this subsystem, from 'info'"}}, &Impl::destroy},
		{"dock_test", "Makes a second ship dock with or undock from the displayed ship. 'state' shows the end of the test in 'dock_test_active' and the result in 'docked'. A docked ship stays until the mode 'stop'.",
			{{"mode", "dock, undock or stop"},
				{"ship", "string: the class of the second ship"},
				{"docker_point", "optional string: dock point of the second ship"},
				{"dockee_point", "optional string: dock point of the displayed ship"}},
			&Impl::dockTest},
		{"bay_test", "Makes a second ship use the fighter bay of the displayed ship. Use 'state' to see when the test stops.",
			{{"mode", "arrival, departure or stop"},
				{"ship", "string: the class of the second ship"},
				{"path", "optional string: the bay path, from 'info'"}},
			&Impl::bayTest},
		{"wait", "Replies after a number of frames or a time. The maximum is 240 seconds. The result has the number of frames.",
			{{"frames", "optional integer: default 1"}, {"seconds", "optional number: use this in place of frames"}}, &Impl::wait},
		{"screenshot", "Writes a PNG file and gives its path.",
			{{"name", "optional string: file name without extension. Letters, digits, '-' and '_' only"},
				{"settle_frames", "optional integer: frames to render before the screenshot, default 5. Temporal effects need more"},
				{"show_ui", "optional bool: keep the lab windows and text in the picture, default false"}},
			&Impl::screenshot},
		{"quit", "Closes the engine.", {}, &Impl::quit},
	};
	return list;
}

void LabAgent::onFrame(LabManager& lab)
{
	auto& impl = *m_impl;

	if (impl.settings == nullptr) {
		impl.settings = std::make_unique<LabAgentSettings>(lab);
	}

	for (auto& line : impl.socket.poll()) {
		impl.requests.push_back({line.client, std::move(line.text)});
	}

	if (impl.pending && !impl.updatePending(lab)) {
		return;
	}

	while (!impl.pending && !impl.requests.empty()) {
		const auto request = std::move(impl.requests.front());
		impl.requests.pop_front();
		impl.executeRequest(lab, request);
	}
}

void LabAgent::Impl::reply(int client, json_t* id, json_t* result)
{
	json_ptr message(json_object());
	json_object_set(message.get(), "id", id);
	json_object_set_new(message.get(), "ok", json_true());
	json_object_set_new(message.get(), "result", result);
	socket.send(client, json_dump_string(message.get(), JSON_COMPACT | JSON_REAL_PRECISION(6)));
}

void LabAgent::Impl::replyError(int client, json_t* id, const SCP_string& message)
{
	json_ptr reply(json_object());
	json_object_set(reply.get(), "id", id);
	json_object_set_new(reply.get(), "ok", json_false());
	json_object_set_new(reply.get(), "error", lab_agent_json_string(message));
	socket.send(client, json_dump_string(reply.get(), JSON_COMPACT));
}

void LabAgent::Impl::executeRequest(LabManager& lab, const Request& request)
{
	json_error_t error;
	const json_ptr message(json_loadb(request.text.data(), request.text.size(), 0, &error));
	if (message == nullptr || !json_is_object(message.get())) {
		// This is not a lab client. A web page could send an HTTP request with commands in its body, so stop here.
		mprintf(("Lab agent: Closed a connection because of a line that is not a JSON object.\n"));
		socket.disconnect(request.client);
		requests.erase(std::remove_if(requests.begin(), requests.end(),
						   [&request](const Request& other) { return other.client == request.client; }),
			requests.end());
		return;
	}

	const json_ptr id(json_object_get(message.get(), "id") != nullptr ? json_incref(json_object_get(message.get(), "id")) : json_null());

	try {
		const char* name = json_string_value(json_object_get(message.get(), "command"));
		if (name == nullptr) {
			throw LabAgentError("The request needs the string 'command'.");
		}

		const auto& all = commands();
		const auto command = std::find_if(all.begin(), all.end(), [name](const Command& entry) { return !strcmp(entry.name, name); });
		if (command == all.end()) {
			throw LabAgentError("The command '" + SCP_string(name) + "' does not exist. Use the command 'help'.");
		}

		const json_ptr empty(json_object());
		json_t* arguments = json_object_get(message.get(), "args");
		if (arguments == nullptr) {
			arguments = empty.get();
		}
		if (!json_is_object(arguments)) {
			throw LabAgentError("'args' must be an object.");
		}
		for (const auto& [argument, value] : json::object_range(arguments)) {
			SCP_UNUSED(value);
			const SCP_string argument_name = argument;
			if (std::none_of(command->arguments.begin(), command->arguments.end(),
					[&argument_name](const ArgumentInfo& entry) { return argument_name == entry.name; })) {
				throw LabAgentError("The command '" + SCP_string(name) + "' has no argument '" + argument_name + "'. Use the command 'help'.");
			}
		}

		mprintf(("Lab agent: %s\n", request.text.c_str()));

		json_t* result = command->execute(*this, lab, Args(arguments));
		if (result != nullptr) {
			reply(request.client, id.get(), result);
		} else {
			pending->client = request.client;
			pending->id.reset(json_incref(id.get()));
		}
	} catch (const std::exception& e) {
		replyError(request.client, id.get(), e.what());
	}
}

// Returns true if the pending command is complete
bool LabAgent::Impl::updatePending(LabManager& lab)
{
	auto& current = *pending;

	if (current.screenshot_requested) {
		// The flip at the end of the last frame wrote the file
		if (current.restore_ui) {
			lab.Renderer->setUiHidden(false);
		}
		tracing::profiler_overlay_set_hidden(false);

		const auto path = os_get_config_path("screenshots/" + current.screenshot + ".png");
		if (file_exists(path)) {
			json_t* result = json_object();
			set_string(result, "path", path);
			json_object_set_new(result, "width", json_integer(gr_screen.max_w));
			json_object_set_new(result, "height", json_integer(gr_screen.max_h));
			reply(current.client, current.id.get(), result);
		} else {
			replyError(current.client, current.id.get(), "The engine did not write the screenshot '" + path + "'.");
		}
		pending.reset();
		return true;
	}

	++current.frames_done;
	const float elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - current.start_time).count();
	const bool frames_complete = !current.seconds && --current.frames_left <= 0;
	// A slow engine can need too much time for many frames, so the time limit is also for frames
	if (!frames_complete && elapsed < current.seconds.value_or(MAX_WAIT_SECONDS)) {
		return false;
	}

	if (!current.screenshot.empty()) {
		// The renderers read the last complete frame, not the frame that is in progress. That frame has the new state.
		gr_request_screenshot(current.screenshot.c_str());
		current.screenshot_requested = true;
		return false;
	}

	json_t* result = json_object();
	json_object_set_new(result, "frames", json_integer(current.frames_done));
	reply(current.client, current.id.get(), result);
	pending.reset();
	return true;
}

json_t* LabAgent::Impl::help(Impl& /*agent*/, LabManager& /*lab*/, const Args& /*args*/)
{
	json_t* result = json_array();
	for (const auto& command : commands()) {
		json_t* arguments = json_object();
		for (const auto& argument : command.arguments) {
			json_object_set_new(arguments, argument.name, json_string(argument.description));
		}

		json_t* entry = json_object();
		json_object_set_new(entry, "command", json_string(command.name));
		json_object_set_new(entry, "description", json_string(command.description));
		json_object_set_new(entry, "args", arguments);
		json_array_append_new(result, entry);
	}
	return result;
}

json_t* LabAgent::Impl::state(Impl& agent, LabManager& lab, const Args& /*args*/)
{
	json_t* result = json_object();
	json_object_set_new(result, "object", object_to_json(lab));
	set_string(result, "background", lab.Renderer->currentMissionBackground);
	json_object_set_new(result, "camera", camera_to_json(lab));
	json_object_set_new(result, "orientation", orientation_to_json(lab));
	json_object_set_new(result, "dock_test_active", json_boolean(lab.isDockTestActive()));
	json_object_set_new(result, "bay_test_active", json_boolean(lab.BayObject >= 0));
	json_object_set_new(result, "docked", json_boolean(lab.CurrentObject >= 0 && object_is_docked(&Objects[lab.CurrentObject])));
	json_object_set_new(result, "renderer", json_string(renderer_name()));
	json_object_set_new(result, "width", json_integer(gr_screen.max_w));
	json_object_set_new(result, "height", json_integer(gr_screen.max_h));
	set_number(result, "fps", Framerate);
	json_object_set_new(result, "settings", agent.settings->values());
	return result;
}

json_t* LabAgent::Impl::list(Impl& agent, LabManager& /*lab*/, const Args& args)
{
	static const SCP_vector<SCP_string> kinds = {"ships", "weapons", "props", "asteroids", "debris", "backgrounds", "settings"};
	const auto kind = args.choice("kind", kinds);
	const auto filter = args.string("filter", "");
	const int limit = args.integer("limit", 1, 100000, 200);

	json_ptr entries(json_array());
	int total = 0;

	// Takes the ownership of the entry
	const auto add = [&](const SCP_string& name, json_t* entry) {
		const json_ptr owner(entry);
		if (name.empty() || !contains(name, filter)) {
			return;
		}
		if (++total <= limit) {
			json_array_append(entries.get(), entry);
		}
	};
	const auto add_all = [&](const SCP_vector<SCP_string>& names) {
		for (const auto& name : names) {
			add(name, lab_agent_json_string(name));
		}
	};

	switch (kind) {
	case 0:
		for (const auto& info : Ship_info) {
			json_t* entry = json_object();
			set_string(entry, "name", info.name);
			if (SCP_vector_inbounds(Species_info, info.species)) {
				set_string(entry, "species", Species_info[info.species].species_name);
			}
			if (SCP_vector_inbounds(Ship_types, info.class_type)) {
				set_string(entry, "type", Ship_types[info.class_type].name);
			}
			add(info.name, entry);
		}
		break;
	case 1:
		for (const auto& info : Weapon_info) {
			json_t* entry = json_object();
			set_string(entry, "name", info.name);
			const char* type = (info.subtype == WP_MISSILE) ? "secondary" : "primary";
			set_string(entry, "type", info.wi_flags[Weapon::Info_Flags::Beam] ? "beam" : type);
			add(info.name, entry);
		}
		break;
	case 2:
		add_all(prop_names());
		break;
	case 3:
		for (const auto& info : Asteroid_info) {
			if (info.type == ASTEROID_TYPE_DEBRIS) {
				continue;
			}
			json_t* subtypes = json_array();
			for (const auto& subtype : info.subtypes) {
				json_array_append_new(subtypes, lab_agent_json_string(subtype.type_name));
			}
			json_t* entry = json_object();
			set_string(entry, "name", info.name);
			json_object_set_new(entry, "subtypes", subtypes);
			add(info.name, entry);
		}
		break;
	case 4:
		add_all(asteroid_names(true));
		break;
	case 5:
		add_all(background_names());
		break;
	default: {
		const json_ptr all(agent.settings->describe());
		for (json_t* entry : json::array_range(all.get())) {
			add(json_string_value(json_object_get(entry, "name")), json_incref(entry));
		}
		break;
	}
	}

	json_t* result = json_object();
	json_object_set_new(result, "total", json_integer(total));
	json_object_set_new(result, "entries", entries.release());
	return result;
}

json_t* LabAgent::Impl::load(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	static const SCP_vector<SCP_string> types = {"ship", "weapon", "prop", "asteroid", "debris"};
	const auto type = args.choice("type", types);
	const auto name = args.string("name");
	if (type != 1 && args.has("tech_model")) {
		throw LabAgentError("The argument 'tech_model' is only for weapons.");
	}
	if (type != 3 && args.has("subtype")) {
		throw LabAgentError("The argument 'subtype' is only for asteroids.");
	}

	switch (type) {
	case 0: {
		const int index = find_name("ship", ship_names(), name);
		check_model_file(Ship_info[index].pof_file);
		lab.changeDisplayedObject(LabMode::Ship, index);
		break;
	}
	case 1: {
		const int index = find_name("weapon", weapon_names(), name);
		const auto& info = Weapon_info[index];
		const bool tech_model = args.boolean("tech_model", false);
		if (tech_model) {
			check_model_file(info.tech_model);
		} else if (info.render_type == WRT_POF && !info.wi_flags[Weapon::Info_Flags::Beam]) {
			check_model_file(info.pofbitmap_name);
		}
		lab.ShowingTechModel = tech_model;
		lab.changeDisplayedObject(LabMode::Weapon, index);
		break;
	}
	case 2: {
		const int index = find_name("prop", prop_names(), name);
		check_model_file(Prop_info[index].pof_file);
		lab.changeDisplayedObject(LabMode::Prop, index);
		break;
	}
	default: {
		const bool debris = (type == 4);
		const int index = find_name(debris ? "debris" : "asteroid", asteroid_names(debris), name);
		const auto& info = Asteroid_info[index];
		int subtype = 0;
		if (args.has("subtype")) {
			SCP_vector<SCP_string> names;
			for (const auto& entry : info.subtypes) {
				names.push_back(entry.type_name);
			}
			subtype = sz2i(args.choice("subtype", names));
		}
		if (!SCP_vector_inbounds(info.subtypes, subtype)) {
			throw LabAgentError("This class has no model.");
		}
		check_model_file(info.subtypes[subtype].pof_filename);
		lab.changeDisplayedObject(LabMode::Asteroid, index, subtype);
		break;
	}
	}

	if (lab.CurrentObject < 0) {
		throw LabAgentError("The engine did not create the object '" + name + "'.");
	}

	json_t* result = json_object();
	json_object_set_new(result, "object", object_to_json(lab));
	json_object_set_new(result, "camera", camera_to_json(lab));
	return result;
}

json_t* LabAgent::Impl::info(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	const bool table = args.boolean("table", false);
	if (lab.CurrentMode == LabMode::None) {
		throw LabAgentError("The lab shows no object. Use the command 'load'.");
	}

	json_ptr result(object_to_json(lab));

	if (table) {
		SCP_string text;
		switch (lab.CurrentMode) {
		case LabMode::Ship:
			text = get_ship_table_text(&Ship_info[lab.CurrentClass]);
			break;
		case LabMode::Weapon:
			text = get_weapon_table_text(&Weapon_info[lab.CurrentClass]);
			break;
		case LabMode::Prop:
			text = get_prop_table_text(&Prop_info[lab.CurrentClass]);
			break;
		default:
			text = get_asteroid_table_text(&Asteroid_info[lab.CurrentClass]);
			break;
		}
		set_string(result.get(), "table", text);
	}

	if (!lab.isSafeForShips()) {
		return result.release();
	}

	auto& shipp = displayed_ship(lab);
	const auto& sip = Ship_info[shipp.ship_info_index];
	const auto* pm = model_get(sip.model_num);

	json_t* model = json_object();
	json_object_set_new(model, "pof_version", json_integer(pm->version));
	json_object_set_new(model, "textures", json_integer(pm->n_textures));
	json_object_set_new(model, "detail_levels", json_integer(pm->n_detail_levels));
	json_object_set_new(model, "min", vector_to_json(pm->mins));
	json_object_set_new(model, "max", vector_to_json(pm->maxs));
	set_string(model, "target_file", sip.pof_file_hud);
	set_string(model, "techroom_file", sip.pof_file_tech);
	set_string(model, "cockpit_file", sip.cockpit_pof_file);
	json_object_set_new(result.get(), "model", model);

	const auto& weapons = shipp.weapons;
	json_object_set_new(result.get(), "primary_banks",
		banks_to_json(weapons.primary_bank_weapons, weapons.num_primary_banks, lab.FirePrimaries.data()));
	json_object_set_new(result.get(), "secondary_banks",
		banks_to_json(weapons.secondary_bank_weapons, weapons.num_secondary_banks, lab.FireSecondaries.data()));

	json_t* subsystems = json_array();
	int index = 0;
	for (const auto* subsys : get_subsystems(shipp)) {
		json_array_append_new(subsystems, subsystem_to_json(lab, subsys, index++));
	}
	json_object_set_new(result.get(), "subsystems", subsystems);

	json_object_set_new(result.get(), "dock_points", map_to_json(get_docking_point_map(sip.model_num)));
	json_object_set_new(result.get(), "bay_paths", map_to_json(get_bay_paths_map(sip.model_num)));

	json_t* animations = json_array();
	for (const auto& trigger : sip.animations.getRegisteredTriggers()) {
		const char* type = animation_type_name(trigger.type);
		if (type == nullptr) {
			continue;
		}
		json_t* entry = json_object();
		json_object_set_new(entry, "type", json_string(type));
		set_string(entry, "name", trigger.name);
		if (trigger.subtype != animation::ModelAnimationSet::SUBTYPE_DEFAULT) {
			json_object_set_new(entry, "subtype", json_integer(trigger.subtype));
		}
		json_array_append_new(animations, entry);
	}
	json_object_set_new(result.get(), "animations", animations);

	return result.release();
}

json_t* LabAgent::Impl::background(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	const auto names = background_names();
	const auto& name = names[find_name("background", names, args.string("name"))];
	lab.Renderer->useBackground(name);

	json_t* result = json_object();
	set_string(result, "background", name);
	return result;
}

json_t* LabAgent::Impl::camera(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	auto& orbit = orbit_camera(lab);

	// Read all arguments before the first change, so that an error changes nothing
	static const SCP_vector<SCP_string> views = {"front", "back", "top", "bottom", "left", "right"};
	const std::optional<size_t> view = args.has("view") ? std::make_optional(args.choice("view", views)) : std::nullopt;
	const std::optional<vec3d> offset = args.has("offset") ? std::make_optional(args.vector("offset")) : std::nullopt;
	const float azimuth = args.number("azimuth", 0.0f);
	const float elevation = args.number("elevation", 0.0f);
	const float distance = args.number("distance", 1.0f);
	if (distance <= 0.0f) {
		throw LabAgentError("The argument 'distance' must be more than 0.");
	}
	if (elevation < -90.0f || elevation > 90.0f) {
		throw LabAgentError("The argument 'elevation' must be from -90 to 90.");
	}

	if (view) {
		orbit.snapToDirection(static_cast<OrbitCamera::SnapDirection>(*view));
		// The views from the top and the bottom keep the old azimuth. Use a fixed value, so that the picture is always the same.
		const auto direction = static_cast<OrbitCamera::SnapDirection>(*view);
		if (direction == OrbitCamera::SnapDirection::Top || direction == OrbitCamera::SnapDirection::Bottom) {
			orbit.setAngles(orbit.getPhi(), -PI_2);
		}
	}
	if (args.has("azimuth") || args.has("elevation")) {
		orbit.setAngles(args.has("elevation") ? to_radians(90.0f - elevation) : orbit.getPhi(),
			args.has("azimuth") ? to_radians(90.0f - azimuth) : orbit.getTheta());
	}
	if (args.has("distance")) {
		orbit.setDistance(distance);
	}
	if (offset) {
		orbit.setPanOffset(*offset);
	}

	return camera_to_json(lab);
}

json_t* LabAgent::Impl::orientation(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	angles target;
	vm_extract_angles_matrix_alternate(&target, &lab.CurrentOrientation);

	const float pitch = args.number("pitch", to_degrees(target.p));
	if (args.has("pitch") && (pitch < -90.0f || pitch > 90.0f)) {
		throw LabAgentError("The argument 'pitch' must be from -90 to 90.");
	}
	target.p = to_radians(pitch);
	target.b = to_radians(args.number("bank", to_degrees(target.b)));
	target.h = to_radians(args.number("heading", to_degrees(target.h)));
	vm_angles_2_matrix(&lab.CurrentOrientation, &target);

	return orientation_to_json(lab);
}

json_t* LabAgent::Impl::set(Impl& agent, LabManager& /*lab*/, const Args& args)
{
	json_t* changes = args.object("settings");
	agent.settings->apply(changes);

	// Give the values that the lab uses now
	const json_ptr values(agent.settings->values());
	json_t* result = json_object();
	for (const auto& [name, value] : json::object_range(changes)) {
		SCP_UNUSED(value);
		json_object_set(result, name, json_object_get(values.get(), name));
	}
	return result;
}

json_t* LabAgent::Impl::reset(Impl& agent, LabManager& lab, const Args& args)
{
	agent.settings->reset();
	lab.Renderer->resetView();
	return state(agent, lab, args);
}

json_t* LabAgent::Impl::fire(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	auto& shipp = displayed_ship(lab);
	static const SCP_vector<SCP_string> groups = {"primary", "secondary", "turret"};
	const auto group = args.choice("group", groups);
	const bool on = args.boolean("on", true);

	if (group == 2) {
		auto* turret = get_subsystem(shipp, args, true);
		const auto aim = args.has("aim") ? static_cast<LabTurretAimType>(args.choice("aim", aim_names())) : LabTurretAimType::UVEC;
		lab.setTurretFire(turret, aim, on);
		return subsystem_to_json(lab, turret, args.integer("subsystem", 0, INT_MAX));
	}

	const auto& weapons = shipp.weapons;
	const int num_banks = (group == 0) ? weapons.num_primary_banks : weapons.num_secondary_banks;
	if (num_banks < 1) {
		throw LabAgentError("This ship has no " + groups[group] + " banks.");
	}

	bool* firing = (group == 0) ? lab.FirePrimaries.data() : lab.FireSecondaries.data();
	if (args.has("bank")) {
		firing[args.integer("bank", 0, num_banks - 1)] = on;
	} else {
		std::fill(firing, firing + num_banks, on);
	}
	return banks_to_json((group == 0) ? weapons.primary_bank_weapons : weapons.secondary_bank_weapons, num_banks, firing);
}

json_t* LabAgent::Impl::setWeapon(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	auto& shipp = displayed_ship(lab);
	static const SCP_vector<SCP_string> groups = {"primary", "secondary"};
	const bool primary = args.choice("group", groups) == 0;
	auto& weapons = args.has("subsystem") ? get_subsystem(shipp, args, true)->weapons : shipp.weapons;

	const int num_banks = primary ? weapons.num_primary_banks : weapons.num_secondary_banks;
	if (num_banks < 1) {
		throw LabAgentError("There are no banks of this group.");
	}
	const int bank = args.integer("bank", 0, num_banks - 1);
	const int weapon_class = find_name("weapon", weapon_names(), args.string("weapon"));
	if ((Weapon_info[weapon_class].subtype != WP_MISSILE) != primary) {
		throw LabAgentError(primary ? "A secondary weapon cannot go into a primary bank." : "A primary weapon cannot go into a secondary bank.");
	}

	int* bank_weapons = primary ? weapons.primary_bank_weapons : weapons.secondary_bank_weapons;
	bank_weapons[bank] = weapon_class;
	return banks_to_json(bank_weapons, num_banks, nullptr);
}

json_t* LabAgent::Impl::animation(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	const auto& shipp = displayed_ship(lab);
	const auto& animations = Ship_info[shipp.ship_info_index].animations;
	const auto type_name = args.string("type");
	const auto name = args.string("name", "");
	const int subtype = args.integer("subtype", INT_MIN, INT_MAX, animation::ModelAnimationSet::SUBTYPE_DEFAULT);
	const auto direction = args.boolean("reverse", false) ? animation::ModelAnimationDirection::RWD : animation::ModelAnimationDirection::FWD;

	// Start only the animations that 'info' shows
	bool started = false;
	int remaining_time = 0;
	SCP_set<std::pair<int, SCP_string>> done;
	auto* pmi = model_get_instance(shipp.model_instance_num);
	for (const auto& trigger : animations.getRegisteredTriggers()) {
		const char* type = animation_type_name(trigger.type);
		if (type == nullptr || !lcase_equal(type, type_name) ||
			(args.has("name") && !lcase_equal(trigger.name, name)) || (args.has("subtype") && trigger.subtype != subtype) ||
			!done.emplace(trigger.subtype, trigger.name).second) {
			continue;
		}
		const auto matches = animations.get(pmi, trigger.type, trigger.name, trigger.subtype);
		started = matches.start(direction) || started;
		remaining_time = std::max(remaining_time, matches.getRemainingTime());
	}
	if (done.empty()) {
		throw LabAgentError("This ship has no animation that matches. Use the command 'info' to see the animations.");
	}

	json_t* result = json_object();
	json_object_set_new(result, "started", json_boolean(started));
	json_object_set_new(result, "remaining_milliseconds", json_integer(remaining_time));
	return result;
}

json_t* LabAgent::Impl::destroy(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	if (args.has("subsystem")) {
		auto& shipp = displayed_ship(lab);
		auto* subsys = get_subsystem(shipp, args, false);
		if (subsys->current_hits <= 0.0f) {
			throw LabAgentError("This subsystem has no hit points.");
		}
		subsys->current_hits = 0;
		do_subobj_destroyed_stuff(&shipp, subsys, nullptr);
		return subsystem_to_json(lab, subsys, args.integer("subsystem", 0, INT_MAX));
	}

	if (!lab.destroyDisplayedObject()) {
		throw LabAgentError("This command needs a displayed ship, asteroid or debris object.");
	}
	return json_object();
}

json_t* LabAgent::Impl::dockTest(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	const auto& shipp = displayed_ship(lab);
	static const SCP_vector<SCP_string> modes = {"dock", "undock", "stop"};
	const auto mode = args.choice("mode", modes);
	if (mode == 2) {
		lab.deleteDockerObject();
		return json_object();
	}

	const int docker_class = find_name("ship", ship_names(), args.string("ship"));
	const auto docker_points = map_values(get_docking_point_map(load_ship_model(docker_class)));
	const auto dockee_points = map_values(get_docking_point_map(Ship_info[shipp.ship_info_index].model_num));
	if (docker_points.empty() || dockee_points.empty()) {
		throw LabAgentError(docker_points.empty() ? "The second ship has no dock points." : "The displayed ship has no dock points.");
	}
	const auto& docker_point = docker_points[args.has("docker_point") ? args.choice("docker_point", docker_points) : 0];
	const auto& dockee_point = dockee_points[args.has("dockee_point") ? args.choice("dockee_point", dockee_points) : 0];

	lab.deleteTestObjects();
	lab.DockerClass = docker_class;
	lab.DockerDockPoint = docker_point;
	lab.DockeeDockPoint = dockee_point;
	if (mode == 0) {
		lab.beginDockingTest();
	} else {
		lab.beginUndockingTest();
	}
	if (lab.DockerObject < 0) {
		throw LabAgentError("The test did not start.");
	}

	json_t* result = json_object();
	set_string(result, "docker_point", docker_point);
	set_string(result, "dockee_point", dockee_point);
	return result;
}

json_t* LabAgent::Impl::bayTest(Impl& /*agent*/, LabManager& lab, const Args& args)
{
	const auto& shipp = displayed_ship(lab);
	static const SCP_vector<SCP_string> modes = {"arrival", "departure", "stop"};
	const auto mode = args.choice("mode", modes);
	if (mode == 2) {
		lab.deleteBayObject();
		return json_object();
	}

	const int bay_class = find_name("ship", ship_names(), args.string("ship"));
	load_ship_model(bay_class);
	const auto paths = map_values(get_bay_paths_map(Ship_info[shipp.ship_info_index].model_num));
	if (paths.empty()) {
		throw LabAgentError("The displayed ship has no fighter bay.");
	}
	const auto path = args.has("path") ? args.choice("path", paths) : 0;

	lab.BayClass = bay_class;
	lab.BayPathMask = static_cast<int>(1u << path);
	lab.BayTestMode = (mode == 0) ? BayMode::Arrival : BayMode::Departure;
	lab.beginBayTest();
	if (lab.BayObject < 0) {
		throw LabAgentError("The test did not start.");
	}

	json_t* result = json_object();
	set_string(result, "path", paths[path]);
	return result;
}

json_t* LabAgent::Impl::wait(Impl& agent, LabManager& /*lab*/, const Args& args)
{
	if (args.has("frames") && args.has("seconds")) {
		throw LabAgentError("Use 'frames' or 'seconds', not both.");
	}

	Pending next;
	next.frames_left = args.integer("frames", 1, MAX_WAIT_FRAMES, 1);
	if (args.has("seconds")) {
		const float seconds = args.number("seconds");
		if (!(seconds >= 0.0f && seconds <= MAX_WAIT_SECONDS)) {
			throw LabAgentError("The argument 'seconds' must be from 0 to " + std::to_string(static_cast<int>(MAX_WAIT_SECONDS)) + ".");
		}
		next.seconds = seconds;
	}
	agent.pending = std::move(next);
	return nullptr;
}

json_t* LabAgent::Impl::screenshot(Impl& agent, LabManager& lab, const Args& args)
{
	auto name = args.string("name", "");
	const int settle_frames = args.integer("settle_frames", 1, MAX_WAIT_FRAMES, DEFAULT_SETTLE_FRAMES);
	const bool show_ui = args.boolean("show_ui", false);

	// The name becomes a part of a path, so do not permit separators or dots
	if (args.has("name") && (name.empty() || name.size() > 100 || !std::all_of(name.begin(), name.end(), [](char c) {
			return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
		}))) {
		throw LabAgentError("The argument 'name' must have 1 to 100 characters. Use only letters, digits, '-' and '_'.");
	}
	if (name.empty()) {
		// The time keeps the files of an earlier run
		const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		name = "lab_" + std::to_string(now) + "_" + std::to_string(agent.screenshot_number++);
	}

	// Remove an old file, because its existence shows later that the screenshot is complete
	const auto path = os_get_config_path("screenshots/" + name + ".png");
	if (std::remove(path.c_str()) != 0 && errno != ENOENT) {
		throw LabAgentError("Cannot replace the file '" + path + "'.");
	}

	Pending next;
	next.frames_left = settle_frames;
	next.screenshot = name;
	if (!show_ui && !lab.Renderer->getUiHidden()) {
		lab.Renderer->setUiHidden(true);
		next.restore_ui = true;
	}
	tracing::profiler_overlay_set_hidden(!show_ui);
	agent.pending = std::move(next);
	return nullptr;
}

json_t* LabAgent::Impl::quit(Impl& /*agent*/, LabManager& /*lab*/, const Args& /*args*/)
{
	gameseq_post_event(GS_EVENT_QUIT_GAME);
	return json_object();
}
