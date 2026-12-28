#include "lab/agent/lab_agent_commands.h"

#include "cfile/cfile.h"
#include "gamesequence/gamesequence.h"
#include "graphics/2d.h"
#include "lab/agent/lab_agent_objects.h"
#include "lab/agent/lab_agent_settings.h"
#include "lab/agent/lab_agent_state.h"
#include "lab/dialogs/lab_ui_helpers.h"
#include "lab/manager/lab_manager.h"
#include "math/floating.h"
#include "mission/missionload.h"
#include "model/model.h"
#include "object/objectdock.h"
#include "ship/ship.h"
#include "ship/shiphit.h"
#include "weapon/weapon.h"

extern float Framerate;

namespace {

constexpr int DEFAULT_SETTLE_FRAMES = 5;

// ------------------------------------------------------------------------------------------------
// Helpers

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

json_ptr backgrounds_to_json()
{
	json_ptr result(json_array());
	for (const auto& name : background_names()) {
		json_ptr entry(json_object());
		set_string(entry.get(), "name", name);
		append_json(result.get(), std::move(entry));
	}
	return result;
}

json_ptr classes_to_json(const LabAgentObjectType& type)
{
	json_ptr result(json_array());
	const auto names = type.names();
	for (size_t i = 0; i < names.size(); ++i) {
		if (names[i].empty()) {
			continue;
		}
		json_ptr entry(json_object());
		set_string(entry.get(), "name", names[i]);
		if (type.describe != nullptr) {
			type.describe(sz2i(i), entry.get());
		}
		append_json(result.get(), std::move(entry));
	}
	return result;
}

// Reads the argument "subsystem". Returns the subsystem and its index.
std::pair<ship_subsys*, int> get_subsystem(ship& shipp, const LabAgentArgs& args, bool must_be_turret)
{
	const auto subsystems = get_subsystems(shipp);
	if (subsystems.empty()) {
		throw LabAgentError("This ship has no subsystems.");
	}
	const int index = args.integer("subsystem", 0, sz2i(subsystems.size()) - 1);
	if (must_be_turret && subsystems[index]->system_info->type != SUBSYSTEM_TURRET) {
		throw LabAgentError("This subsystem is not a turret. Use the command 'info' to find the turrets.");
	}
	return {subsystems[index], index};
}

enum class WeaponGroup { Primary, Secondary, Turret };

struct WeaponBanks {
	int* weapons;
	int count;
};

WeaponBanks get_banks(ship_weapon& weapons, bool primary)
{
	const WeaponBanks banks = primary ? WeaponBanks{weapons.primary_bank_weapons, weapons.num_primary_banks}
									  : WeaponBanks{weapons.secondary_bank_weapons, weapons.num_secondary_banks};
	if (banks.count < 1) {
		throw LabAgentError(primary ? "There are no primary banks." : "There are no secondary banks.");
	}
	return banks;
}

// Reads the name of a dock point or a bay path. Returns its key, or the first key if there is no argument.
int choose_point(const LabAgentArgs& args, const char* argument, const SCP_map<int, SCP_string>& points)
{
	LabAgentChoices<int> choices;
	for (const auto& [key, name] : points) {
		choices.emplace_back(name.c_str(), key);
	}
	return args.choice(argument, choices, points.begin()->first);
}

// ------------------------------------------------------------------------------------------------
// Commands

LabAgentResult command_help(const LabAgentContext& /*context*/, const LabAgentArgs& /*args*/)
{
	json_ptr result(json_array());
	for (const auto& command : lab_agent_commands()) {
		json_ptr arguments(json_object());
		for (const auto& argument : command.arguments) {
			set_string(arguments.get(), argument.name, argument.description);
		}

		json_ptr entry(json_object());
		set_string(entry.get(), "command", command.name);
		set_string(entry.get(), "description", command.description);
		set_json(entry.get(), "args", std::move(arguments));
		append_json(result.get(), std::move(entry));
	}
	return result;
}

LabAgentResult command_state(const LabAgentContext& context, const LabAgentArgs& /*args*/)
{
	const auto& lab = context.lab;

	json_ptr result(json_object());
	set_json(result.get(), "object", object_to_json(lab));
	set_string(result.get(), "background", lab.Renderer->currentMissionBackground);
	set_json(result.get(), "camera", camera_to_json(lab));
	set_json(result.get(), "orientation", orientation_to_json(lab));
	set_bool(result.get(), "dock_test_active", lab.isDockTestActive());
	set_bool(result.get(), "docked", lab.CurrentObject >= 0 && object_is_docked(&Objects[lab.CurrentObject]));
	set_bool(result.get(), "bay_test_active", lab.BayObject >= 0);
	set_string(result.get(), "renderer", renderer_name());
	set_integer(result.get(), "width", gr_screen.max_w);
	set_integer(result.get(), "height", gr_screen.max_h);
	set_number(result.get(), "fps", Framerate);
	set_json(result.get(), "settings", context.settings.values());
	return result;
}

LabAgentResult command_list(const LabAgentContext& context, const LabAgentArgs& args)
{
	// Each source makes one entry for each name. An entry is an object with the member "name".
	using Source = std::function<json_ptr()>;
	LabAgentChoices<Source> kinds;
	for (const auto& type : lab_agent_object_types()) {
		kinds.emplace_back(type.plural, [&type]() { return classes_to_json(type); });
	}
	kinds.emplace_back("backgrounds", backgrounds_to_json);
	kinds.emplace_back("settings", [&context]() { return context.settings.describe(); });

	const auto source = args.choice("kind", kinds);
	const auto filter = args.string("filter", "");
	const int limit = args.integer("limit", 1, 100000, 200);

	const auto all = source();
	json_ptr entries(json_array());
	int total = 0;
	for (json_t* entry : json::array_range(all.get())) {
		if (contains_text(json_string_value(json_object_get(entry, "name")), filter) && ++total <= limit) {
			json_array_append(entries.get(), entry);
		}
	}

	json_ptr result(json_object());
	set_integer(result.get(), "total", total);
	set_json(result.get(), "entries", std::move(entries));
	return result;
}

LabAgentResult command_load(const LabAgentContext& context, const LabAgentArgs& args)
{
	auto& lab = context.lab;
	LabAgentChoices<const LabAgentObjectType*> types;
	for (const auto& entry : lab_agent_object_types()) {
		types.emplace_back(entry.name, &entry);
	}

	const auto* type = args.choice("type", types);
	const int class_index = find_name(type->name, type->names(), args.string("name"));
	for (const auto& [name, other] : types) {
		const char* argument = other->load_argument;
		if (argument != nullptr && other != type && args.has(argument)) {
			throw LabAgentError("The argument '" + SCP_string(argument) + "' is only for the type '" + name + "'.");
		}
	}

	type->load(lab, class_index, args);
	if (lab.CurrentObject < 0) {
		throw LabAgentError("The engine did not create the object '" + type->names()[class_index] + "'.");
	}

	json_ptr result(json_object());
	set_json(result.get(), "object", object_to_json(lab));
	set_json(result.get(), "camera", camera_to_json(lab));
	return result;
}

LabAgentResult command_info(const LabAgentContext& context, const LabAgentArgs& args)
{
	const auto& lab = context.lab;
	const auto* type = displayed_object_type(lab);
	if (type == nullptr) {
		throw LabAgentError("The lab shows no object. Use the command 'load'.");
	}

	auto result = object_to_json(lab);
	if (args.boolean("table", false)) {
		set_string(result.get(), "table", type->table_text(lab.CurrentClass));
	}
	if (lab.isSafeForShips()) {
		add_ship_info(lab, result.get());
	}
	return result;
}

LabAgentResult command_background(const LabAgentContext& context, const LabAgentArgs& args)
{
	const auto names = background_names();
	const auto& name = names[find_name("background", names, args.string("name"))];
	context.lab.Renderer->useBackground(name);

	json_ptr result(json_object());
	set_string(result.get(), "background", name);
	return result;
}

LabAgentResult command_camera(const LabAgentContext& context, const LabAgentArgs& args)
{
	const auto& lab = context.lab;
	auto& orbit = orbit_camera(lab);

	// Read all arguments before the first change, so that an error changes nothing
	using Direction = OrbitCamera::SnapDirection;
	static const LabAgentChoices<Direction> views = {{"front", Direction::Front}, {"back", Direction::Back}, {"top", Direction::Top},
		{"bottom", Direction::Bottom}, {"left", Direction::Left}, {"right", Direction::Right}};
	const std::optional<Direction> view = args.has("view") ? std::make_optional(args.choice("view", views)) : std::nullopt;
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
		orbit.snapToDirection(*view);
		// The views from the top and the bottom keep the old azimuth. Use a fixed value, so that the picture is always the same.
		if (*view == Direction::Top || *view == Direction::Bottom) {
			orbit.setAngles(orbit.getPhi(), -PI_2);
		}
	}
	if (args.has("azimuth") || args.has("elevation")) {
		orbit.setAngles(args.has("elevation") ? fl_radians(90.0f - elevation) : orbit.getPhi(),
			args.has("azimuth") ? fl_radians(90.0f - azimuth) : orbit.getTheta());
	}
	if (args.has("distance")) {
		orbit.setDistance(distance);
	}
	if (offset) {
		orbit.setPanOffset(*offset);
	}

	return camera_to_json(lab);
}

LabAgentResult command_orientation(const LabAgentContext& context, const LabAgentArgs& args)
{
	auto& lab = context.lab;
	angles target;
	vm_extract_angles_matrix_alternate(&target, &lab.CurrentOrientation);

	const float pitch = args.number("pitch", fl_degrees(target.p));
	if (args.has("pitch") && (pitch < -90.0f || pitch > 90.0f)) {
		throw LabAgentError("The argument 'pitch' must be from -90 to 90.");
	}
	target.p = fl_radians(pitch);
	target.b = fl_radians(args.number("bank", fl_degrees(target.b)));
	target.h = fl_radians(args.number("heading", fl_degrees(target.h)));
	vm_angles_2_matrix(&lab.CurrentOrientation, &target);

	return orientation_to_json(lab);
}

LabAgentResult command_set(const LabAgentContext& context, const LabAgentArgs& args)
{
	json_t* changes = args.object("settings");
	context.settings.apply(changes);

	// Give the values that the lab uses now
	const auto values = context.settings.values();
	json_ptr result(json_object());
	for (const auto& [name, value] : json::object_range(changes)) {
		SCP_UNUSED(value);
		json_object_set(result.get(), name, json_object_get(values.get(), name));
	}
	return result;
}

LabAgentResult command_reset(const LabAgentContext& context, const LabAgentArgs& args)
{
	context.settings.reset();
	context.lab.Renderer->resetView();
	return command_state(context, args);
}

LabAgentResult command_fire(const LabAgentContext& context, const LabAgentArgs& args)
{
	auto& lab = context.lab;
	auto& shipp = displayed_ship(lab);
	static const LabAgentChoices<WeaponGroup> groups = {
		{"primary", WeaponGroup::Primary}, {"secondary", WeaponGroup::Secondary}, {"turret", WeaponGroup::Turret}};
	const auto group = args.choice("group", groups);
	const bool on = args.boolean("on", true);

	if (group == WeaponGroup::Turret) {
		const auto [turret, index] = get_subsystem(shipp, args, true);
		lab.setTurretFire(turret, args.choice("aim", turret_aim_types(), LabTurretAimType::UVEC), on);
		return subsystem_to_json(lab, turret, index);
	}

	const bool primary = group == WeaponGroup::Primary;
	const auto banks = get_banks(shipp.weapons, primary);
	bool* firing = primary ? lab.FirePrimaries.data() : lab.FireSecondaries.data();
	if (args.has("bank")) {
		firing[args.integer("bank", 0, banks.count - 1)] = on;
	} else {
		std::fill(firing, firing + banks.count, on);
	}
	return banks_to_json(banks.weapons, banks.count, firing);
}

LabAgentResult command_set_weapon(const LabAgentContext& context, const LabAgentArgs& args)
{
	auto& shipp = displayed_ship(context.lab);
	static const LabAgentChoices<bool> groups = {{"primary", true}, {"secondary", false}};
	const bool primary = args.choice("group", groups);
	const auto banks = get_banks(args.has("subsystem") ? get_subsystem(shipp, args, true).first->weapons : shipp.weapons, primary);

	const int bank = args.integer("bank", 0, banks.count - 1);
	const int weapon_class = find_weapon_class(args.string("weapon"));
	if ((Weapon_info[weapon_class].subtype != WP_MISSILE) != primary) {
		throw LabAgentError(primary ? "A secondary weapon cannot go into a primary bank." : "A primary weapon cannot go into a secondary bank.");
	}

	banks.weapons[bank] = weapon_class;
	return banks_to_json(banks.weapons, banks.count, nullptr);
}

LabAgentResult command_animation(const LabAgentContext& context, const LabAgentArgs& args)
{
	const auto& lab = context.lab;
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

	json_ptr result(json_object());
	set_bool(result.get(), "started", started);
	set_integer(result.get(), "remaining_milliseconds", remaining_time);
	return result;
}

LabAgentResult command_destroy(const LabAgentContext& context, const LabAgentArgs& args)
{
	auto& lab = context.lab;
	if (args.has("subsystem")) {
		auto& shipp = displayed_ship(lab);
		const auto [subsys, index] = get_subsystem(shipp, args, false);
		if (subsys->current_hits <= 0.0f) {
			throw LabAgentError("This subsystem has no hit points.");
		}
		subsys->current_hits = 0;
		do_subobj_destroyed_stuff(&shipp, subsys, nullptr);
		return subsystem_to_json(lab, subsys, index);
	}

	if (!lab.destroyDisplayedObject()) {
		throw LabAgentError("This command needs a displayed ship, asteroid or debris object.");
	}
	return json_ptr(json_object());
}

LabAgentResult command_dock_test(const LabAgentContext& context, const LabAgentArgs& args)
{
	auto& lab = context.lab;
	const auto& shipp = displayed_ship(lab);
	enum class Mode { Dock, Undock, Stop };
	static const LabAgentChoices<Mode> modes = {{"dock", Mode::Dock}, {"undock", Mode::Undock}, {"stop", Mode::Stop}};
	const auto mode = args.choice("mode", modes);
	if (mode == Mode::Stop) {
		lab.deleteDockerObject();
		return json_ptr(json_object());
	}

	const int docker_class = find_ship_class(args.string("ship"));
	const auto docker_points = get_docking_point_map(load_ship_model(docker_class));
	const auto dockee_points = get_docking_point_map(Ship_info[shipp.ship_info_index].model_num);
	if (docker_points.empty() || dockee_points.empty()) {
		throw LabAgentError(docker_points.empty() ? "The second ship has no dock points." : "The displayed ship has no dock points.");
	}
	const auto& docker_point = docker_points.at(choose_point(args, "docker_point", docker_points));
	const auto& dockee_point = dockee_points.at(choose_point(args, "dockee_point", dockee_points));

	lab.deleteTestObjects();
	lab.DockerClass = docker_class;
	lab.DockerDockPoint = docker_point;
	lab.DockeeDockPoint = dockee_point;
	if (mode == Mode::Dock) {
		lab.beginDockingTest();
	} else {
		lab.beginUndockingTest();
	}
	if (lab.DockerObject < 0) {
		throw LabAgentError("The test did not start.");
	}

	json_ptr result(json_object());
	set_string(result.get(), "docker_point", docker_point);
	set_string(result.get(), "dockee_point", dockee_point);
	return result;
}

LabAgentResult command_bay_test(const LabAgentContext& context, const LabAgentArgs& args)
{
	auto& lab = context.lab;
	const auto& shipp = displayed_ship(lab);
	enum class Mode { Arrival, Departure, Stop };
	static const LabAgentChoices<Mode> modes = {{"arrival", Mode::Arrival}, {"departure", Mode::Departure}, {"stop", Mode::Stop}};
	const auto mode = args.choice("mode", modes);
	if (mode == Mode::Stop) {
		lab.deleteBayObject();
		return json_ptr(json_object());
	}

	const int bay_class = find_ship_class(args.string("ship"));
	load_ship_model(bay_class);
	const auto paths = get_bay_paths_map(Ship_info[shipp.ship_info_index].model_num);
	if (paths.empty()) {
		throw LabAgentError("The displayed ship has no fighter bay.");
	}
	const auto path = choose_point(args, "path", paths);

	lab.BayClass = bay_class;
	lab.BayPathMask = static_cast<int>(1U << path);
	lab.BayTestMode = (mode == Mode::Arrival) ? BayMode::Arrival : BayMode::Departure;
	lab.beginBayTest();
	if (lab.BayObject < 0) {
		throw LabAgentError("The test did not start.");
	}

	json_ptr result(json_object());
	set_string(result.get(), "path", paths.at(path));
	return result;
}

LabAgentResult command_wait(const LabAgentContext& /*context*/, const LabAgentArgs& args)
{
	if (!args.has("seconds")) {
		return std::make_unique<WaitTask>(FrameCounter(args.integer("frames", 1, FrameCounter::MAX_FRAMES, 1)));
	}
	if (args.has("frames")) {
		throw LabAgentError("Use 'frames' or 'seconds', not both.");
	}

	const float seconds = args.number("seconds");
	if (!(seconds >= 0.0f && seconds <= FrameCounter::MAX_SECONDS)) {
		throw LabAgentError("The argument 'seconds' must be from 0 to " + std::to_string(static_cast<int>(FrameCounter::MAX_SECONDS)) + ".");
	}
	return std::make_unique<WaitTask>(FrameCounter(INT_MAX, seconds));
}

LabAgentResult command_screenshot(const LabAgentContext& context, const LabAgentArgs& args)
{
	auto name = args.string("name", "");

	// The name becomes a part of a path, so do not permit separators or dots
	if (args.has("name") && (name.empty() || name.size() > 100 || !std::all_of(name.begin(), name.end(), [](char c) {
			return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
		}))) {
		throw LabAgentError("The argument 'name' must have 1 to 100 characters. Use only letters, digits, '-' and '_'.");
	}
	if (name.empty()) {
		// The time keeps the files of an earlier run
		static int number = 0;
		const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		name = "lab_" + std::to_string(now) + "_" + std::to_string(number++);
	}

	return std::make_unique<ScreenshotTask>(context.lab, name, args.integer("settle_frames", 1, FrameCounter::MAX_FRAMES, DEFAULT_SETTLE_FRAMES),
		args.boolean("show_ui", false));
}

LabAgentResult command_quit(const LabAgentContext& /*context*/, const LabAgentArgs& /*args*/)
{
	gameseq_post_event(GS_EVENT_QUIT_GAME);
	return json_ptr(json_object());
}

} // namespace

const SCP_vector<LabAgentCommand>& lab_agent_commands()
{
	static const SCP_vector<LabAgentCommand> commands = {
		{"help", "Describes all commands.", {}, command_help},
		{"state", "Gives the displayed object, the background, the camera, the orientation, the settings and the frame rate.", {},
			command_state},
		{"list", "Gives the names that other commands use.",
			{{"kind", "ships, weapons, props, asteroids, debris, backgrounds or settings"},
				{"filter", "optional string: give only the names that contain this text"},
				{"limit", "optional integer: maximum number of entries, default 200"}},
			command_list},
		{"load", "Shows a new object. This resets the orientation, the camera offset and the camera distance.",
			{{"type", "ship, weapon, prop, asteroid or debris"},
				{"name", "string: the class name"},
				{"subtype", "optional string: the asteroid subtype, default is the first"},
				{"tech_model", "optional bool: show the tech model of a weapon"}},
			command_load},
		{"info", "Gives details of the displayed object. For a ship: subsystems, weapon banks, dock points, bay paths and animations.",
			{{"table", "optional bool: include the table text"}}, command_info},
		{"background", "Loads the background of a mission. 'None' removes the background. Without a background, objects have no lighting.",
			{{"name", "string: the mission file without its extension, or 'None'"}}, command_background},
		{"camera", "Moves the camera. The camera always looks at the object. All arguments are optional.",
			{{"view", "front, back, top, bottom, left or right: show this side and fit the object to the screen"},
				{"azimuth", "degrees: 0 shows the front, 90 shows the right side"},
				{"elevation", "degrees from -89.4 to 89.4: 90 is above the object"},
				{"distance", "meters from the object"},
				{"offset", "[x, y, z] in meters: moves the point that the camera looks at"}},
			command_camera},
		{"orientation", "Turns the object. An angle that is not given does not change.",
			{{"pitch", "degrees from -90 to 90"}, {"bank", "degrees"}, {"heading", "degrees"}}, command_orientation},
		{"set", "Changes settings. If one value is not correct, nothing changes. Use 'list' with the kind 'settings' to see all settings.",
			{{"settings", "object: setting names and their new values"}}, command_set},
		{"reset", "Sets the camera and the settings to the values that they have directly after the current object and background load. Does not change the volumetric settings.", {}, command_reset},
		{"fire", "Starts or stops a weapon bank or a turret of the displayed ship. A bank continues to fire until you stop it.",
			{{"group", "primary, secondary or turret"},
				{"bank", "integer: the bank, for primary and secondary. Without it, all banks"},
				{"subsystem", "integer: the subsystem index of the turret, from 'info'"},
				{"aim", "optional, for a turret: random, forward or initial. Default is forward"},
				{"on", "optional bool: false stops the weapon, default true"}},
			command_fire},
		{"set_weapon", "Puts a different weapon into a bank of the displayed ship or of one of its turrets.",
			{{"group", "primary or secondary"},
				{"bank", "integer: the bank"},
				{"weapon", "string: the weapon name"},
				{"subsystem", "optional integer: the subsystem index of a turret, from 'info'"}},
			command_set_weapon},
		{"animation", "Starts an animation of the displayed ship.",
			{{"type", "string: the animation type, from 'info'"},
				{"name", "optional string: the animation name, from 'info'"},
				{"subtype", "optional integer: the subtype, from 'info'"},
				{"reverse", "optional bool: play in the opposite direction"}},
			command_animation},
		{"destroy", "Destroys the displayed ship, asteroid or debris object, or one subsystem of the ship. Use 'load' to show the object again.",
			{{"subsystem", "optional integer: destroy only this subsystem, from 'info'"}}, command_destroy},
		{"dock_test", "Makes a second ship dock with or undock from the displayed ship. 'state' shows the end of the test in 'dock_test_active' and the result in 'docked'. A docked ship stays until the mode 'stop'.",
			{{"mode", "dock, undock or stop"},
				{"ship", "string: the class of the second ship"},
				{"docker_point", "optional string: dock point of the second ship"},
				{"dockee_point", "optional string: dock point of the displayed ship"}},
			command_dock_test},
		{"bay_test", "Makes a second ship use the fighter bay of the displayed ship. Use 'state' to see when the test stops.",
			{{"mode", "arrival, departure or stop"},
				{"ship", "string: the class of the second ship"},
				{"path", "optional string: the bay path, from 'info'"}},
			command_bay_test},
		{"wait", "Replies after a number of frames or a time. The maximum is 240 seconds. The result has the number of frames.",
			{{"frames", "optional integer: default 1"}, {"seconds", "optional number: use this in place of frames"}}, command_wait},
		{"screenshot", "Writes a PNG file and gives its path.",
			{{"name", "optional string: file name without extension. Letters, digits, '-' and '_' only"},
				{"settle_frames", "optional integer: frames to render before the screenshot, default 5. Temporal effects need more"},
				{"show_ui", "optional bool: keep the lab windows and text in the picture, default false"}},
			command_screenshot},
		{"quit", "Closes the engine.", {}, command_quit},
	};
	return commands;
}
