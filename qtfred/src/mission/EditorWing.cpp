#include "Editor.h"
#include "object.h"

#include "mission/dialogs/FormWingDialogModel.h"

#include <globalincs/linklist.h>
#include <globalincs/utility.h>
#include <missioneditor/common.h>
#include <object/objectdock.h>
#include <ship/ship.h>

namespace {

const int MULTI_WING = 999999;

}

namespace fso {
namespace fred {

void Editor::clear_deleted_wing(int wing_num)
{
	delete_reinforcement(Wings[wing_num].name);

	invalidate_references(Wings[wing_num].name, sexp_ref_type::WING);

	Wings[wing_num].wave_count = 0;
	Wings[wing_num].wing_squad_filename[0] = '\0';
	Wings[wing_num].wing_insignia_texture = -1;

	if (cur_wing == wing_num) {
		set_cur_wing(-1);
	}

	free_sexp2(Wings[wing_num].arrival_cue);
	free_sexp2(Wings[wing_num].departure_cue);

	Num_wings--;
	missionChanged();

	update_custom_wing_indexes();
}

int Editor::delete_wing(int wing_num, int bypass)
{
	int i, r;

	if (already_deleting_wing) {
		return 0;
	}

	r = check_wing_dependencies(wing_num);
	if (r) {
		return r;
	}

	already_deleting_wing = true;

	int kept = 0;
	if (!bypass) {
		// last to first, because a deleted ship's slot and name go to the last ship
		for (i = Wings[wing_num].wave_count - 1; i >= 0; i--) {
			r = delete_object(wing_objects[wing_num][i]);
			if (r) {
				kept = r;
			}
			if (r == 2) { // canceled
				break;
			}
		}
	}

	already_deleting_wing = false;

	// a ship that is kept, such as the only player start, keeps its wing
	if (kept) {
		return kept;
	}

	clear_deleted_wing(wing_num);
	return 0;
}
void Editor::set_cur_wing(int wing)
{
	cur_wing = wing;
	/*	if (cur_ship != -1)
			Assert(cur_wing == Ships[cur_ship].wingnum);
		if ((cur_object_index != -1) && (Objects[cur_object_index].type == OBJ_SHIP))
			Assert(cur_wing == Ships[Objects[cur_object_index].instance].wingnum);*/
	updateAllViewports();
	// TODO: Add notification for a changed selection
}

bool Editor::all_ships_marked(int wing_num) const
{
	for (int i = 0; i < Wings[wing_num].wave_count; i++) {
		if (!Objects[wing_objects[wing_num][i]].flags[Object::Object_Flags::Marked]) {
			return false;
		}
	}

	return Wings[wing_num].wave_count > 0;
}

int Editor::create_wing()
{
	char msg[1024];
	int i, ship, wing = -1, waypoints = 0, count = 0, illegal_ships = 0;
	int leader, leader_team;
	object* ptr;

	if (!query_valid_object(currentObject)) {
		return -1;
	}

	leader = currentObject;
	ptr = GET_FIRST(&obj_used_list);
	while (ptr != END_OF_LIST(&obj_used_list)) {
		if (((ptr->type == OBJ_SHIP) || (ptr->type == OBJ_START)) && (ptr->flags[Object::Object_Flags::Marked])) {
			count++;
			i = -1;
			switch (ptr->type) {
			case OBJ_SHIP:
			case OBJ_START:
				i = Ships[ptr->instance].wingnum;
				break;
			}

			if (i >= 0) {
				if (wing < 0) {
					wing = i;
				} else if (wing != i) {
					wing = MULTI_WING;
				}
			}
		}

		ptr = GET_NEXT(ptr);
	}

	if (count > MAX_SHIPS_PER_WING) {
		sprintf(msg,
			"You have too many ships marked!\n"
			"A wing is limited to %d ships total",
			MAX_SHIPS_PER_WING);

		_lastActiveViewport->dialogProvider->showButtonDialog(DialogType::Error, "Error", msg, {DialogButton::Ok});
		return -1;
	}

	if ((wing >= 0) && (wing != MULTI_WING)) {
		sprintf(msg, "Do you want to reform wing \"%s\"?", Wings[wing].name);
		auto button = _lastActiveViewport->dialogProvider->showButtonDialog(DialogType::Question,
			"Query",
			msg,
			{DialogButton::Yes, DialogButton::No, DialogButton::Cancel});
		if (button == DialogButton::Cancel) {
			return -1;
		} else if (button == DialogButton::No) {
			wing = -1;
		} else { // must be IDYES
			for (i = 1; i <= count; i++) {
				wing_bash_ship_name(msg, Wings[wing].name, i);
				ship = ship_name_lookup(msg, 1);
				if (ship >= 0 && Ships[ship].wingnum != wing &&
					!Objects[Ships[ship].objnum].flags[Object::Object_Flags::Marked]) {
					strcat_s(msg, " is the name of a ship outside the wing, so the wing can't be reformed");
					_lastActiveViewport->dialogProvider->showButtonDialog(DialogType::Error,
						"Error",
						msg,
						{DialogButton::Ok});
					return -1;
				}
			}

			for (i = Wings[wing].wave_count - 1; i >= 0; i--) {
				ptr = &Objects[wing_objects[wing][i]];
				switch (ptr->type) {
				case OBJ_SHIP:
					remove_ship_from_wing(ptr->instance, 0);
					break;

				case OBJ_START:
					remove_player_from_wing(ptr->instance, 0);
					break;

				default:
					Int3(); // shouldn't be in a wing!
				}
			}

			Assert(!Wings[wing].wave_count);
			Num_wings--;
		}

	} else {
		wing = -1;
	}

	if (wing < 0) {
		// a wing that loses all its ships is deleted, so ask about that while nothing has changed yet
		for (i = 0; i < MAX_WINGS; i++) {
			if (all_ships_marked(i) && check_wing_dependencies(i)) {
				return -1;
			}
		}

		wing = find_free_wing();

		if (wing < 0) {
			_lastActiveViewport->dialogProvider->showButtonDialog(DialogType::Error,
				"Error",
				"Too many wings, can't create more!",
				{DialogButton::Ok});

			return -1;
		}

		Wings[wing].clear();
		Wings[wing].arrival_cue = Locked_sexp_true;
		Wings[wing].departure_cue = Locked_sexp_false;

		auto dlg = _lastActiveViewport->dialogProvider->createFormWingDialog();

		if (!_lastActiveViewport->dialogProvider->showModalDialog(dlg.get())) {
			return -1;
		}

		SCP_truncate_copy(Wings[wing].name, dlg->getModel()->getName(), NAME_LENGTH - 4);

		// if this name has a hash, create a default display name
		if (get_pointer_to_first_hash_symbol(Wings[wing].name))
		{
			Wings[wing].display_name = Wings[wing].name;
			end_string_at_first_hash_symbol(Wings[wing].display_name);
			Wings[wing].flags.set(Ship::Wing_Flags::Has_display_name);
		}
		// otherwise reset the display name
		else
		{
			Wings[wing].display_name = "";
			Wings[wing].flags.remove(Ship::Wing_Flags::Has_display_name);
		}
	}

	setupCurrentObjectIndices(-1);
	ptr = GET_FIRST(&obj_used_list);
	while (ptr != END_OF_LIST(&obj_used_list)) {
		if (ptr->flags[Object::Object_Flags::Marked]) {
			//			if ((ptr->type == OBJ_START) && (ptr->instance)) {
			//				starts++;
			//				unmark_object(OBJ_INDEX(ptr));

			//			} else if (ptr->type == OBJ_WAYPOINT) {
			if (ptr->type == OBJ_WAYPOINT) {
				waypoints++;
				unmarkObject(OBJ_INDEX(ptr));

			} else if (ptr->type == OBJ_SHIP) {
				int ship_type = ship_query_general_type(ptr->instance);
				if (ship_type < 0 || !(Ship_types[ship_type].flags[Ship::Type_Info_Flags::AI_can_form_wing])) {
					illegal_ships++;
					unmarkObject(OBJ_INDEX(ptr));
				}

			} else if (ptr->type != OBJ_START) {
				unmarkObject(OBJ_INDEX(ptr));
			}
		}

		ptr = GET_NEXT(ptr);
	}

	// if this wing is a player starting wing, automatically set the hotkey for this wing
	for (i = 0; i < MAX_STARTING_WINGS; i++) {
		if (!stricmp(Wings[wing].name, Starting_wing_names[i])) {
			Wings[wing].hotkey = i;
			break;
		}
	}

	count = 0;
	if ((Player_start_shipnum >= 0) && (Player_start_shipnum < MAX_SHIPS) && (Ships[Player_start_shipnum].objnum >= 0)
		&& Objects[Ships[Player_start_shipnum].objnum].flags[Object::Object_Flags::Marked]) {
		count = 1;
	}

	// this also gives every marked ship a free name, so that none of them has a name that another one gets below
	for (auto objp : list_range(&obj_used_list)) {
		if (objp->flags[Object::Object_Flags::Marked]) {
			remove_ship_from_wing(objp->instance);
		}
	}

	ptr = GET_FIRST(&obj_used_list);
	while (ptr != END_OF_LIST(&obj_used_list)) {
		if (ptr->flags[Object::Object_Flags::Marked]) {
			if ((ptr->type == OBJ_START) && (ptr->instance == Player_start_shipnum)) {
				i = 0; // player 1 start always goes to front of the wing
			} else {
				i = count++;
			}

			Assert((ptr->type == OBJ_SHIP) || (ptr->type == OBJ_START));
			ship = ptr->instance;

			wing_bash_ship_name(msg, Wings[wing].name, i + 1);
			rename_ship(ship, msg);
			// bash it again for the display name
			wing_bash_ship_name(&Ships[ship], &Wings[wing], i + 1, true);

			Wings[wing].ship_index[i] = ship;
			Ships[ship].wingnum = wing;
			if (Ships[ship].arrival_cue >= 0) {
				free_sexp2(Ships[ship].arrival_cue);
			}

			Ships[ship].arrival_cue = Locked_sexp_false;
			if (Ships[ship].departure_cue >= 0) {
				free_sexp2(Ships[ship].departure_cue);
			}

			Ships[ship].departure_cue = Locked_sexp_false;

			wing_objects[wing][i] = OBJ_INDEX(ptr);
			if (OBJ_INDEX(ptr) == leader) {
				Wings[wing].special_ship = i;
			}
		}

		ptr = GET_NEXT(ptr);
	}

	if (!count) { // this should never happen, so if it does, needs to be fixed now.
		Error(LOCATION, "No valid ships were selected to form wing from");
	}

	Wings[wing].wave_count = count;
	Num_wings++;

	//	if (starts)
	//		Fred_main_wnd->MessageBox("Multi-player starting points can't be part of a wing!\n"
	//			"All marked multi-player starting points were ignored",
	//			"Error", MB_ICONEXCLAMATION);

	if (waypoints) {
		_lastActiveViewport->dialogProvider->showButtonDialog(DialogType::Error,
			"Error",
			"Waypoints can't be part of a wing!\n"
			"All marked waypoints were ignored",
			{DialogButton::Ok});
	}

	if (illegal_ships) {
		_lastActiveViewport->dialogProvider->showButtonDialog(DialogType::Error,
			"Error",
			"Some ship types aren't allowed to be in a wing.\n"
			"All marked ships of these types were ignored",
			{DialogButton::Ok});
	}

	leader_team = Ships[Wings[wing].ship_index[Wings[wing].special_ship]].team;
	for (i = 0; i < Wings[wing].wave_count; i++) {
		if (Ships[Wings[wing].ship_index[i]].team != leader_team) {
			_lastActiveViewport->dialogProvider->showButtonDialog(DialogType::Warning,
				"Warning",
				"Wing contains ships on different teams",
				{DialogButton::Ok});
			break;
		}
	}

	mark_wing(wing, LockedObjects::Include);

	update_custom_wing_indexes();

	missionChanged();
	return 0;
}

void Editor::remove_player_from_wing(int player, int min) { remove_ship_from_wing(player, min); }
void Editor::remove_ship_from_wing(int ship, int min)
{
	char buf[256];
	int i, wing, end;

	// the rename comes first and picks a free name, because everything that refers to a ship goes by its name and would
	// be mixed up while two ships share one
	int number = ship;
	int other;
	do {
		snprintf(buf, NAME_LENGTH, "%.*s %d", NAME_LENGTH - 8, Ship_info[Ships[ship].ship_info_index].name, number++);
		other = ship_name_lookup(buf, 1);
	} while (other >= 0 && other != ship);
	rename_ship(ship, buf);

	wing = Ships[ship].wingnum;
	if (wing != -1) {
		// a ship in a wing has a false cue, so on its own it would never arrive; if the wing's cue is false too, a docked
		// ship arrives with the ship it is docked to
		const bool arrives_docked =
			Wings[wing].arrival_cue == Locked_sexp_false && object_is_docked(&Objects[Ships[ship].objnum]);

		if (Wings[wing].wave_count == min) {
			clear_deleted_wing(wing);
		} else {
			i = Wings[wing].wave_count;
			end = i - 1;
			while (i--) {
				if (wing_objects[wing][i] == Ships[ship].objnum) {
					break;
				}
			}

			Assert(i != -1); // Error, object should be in wing.
			if (Wings[wing].special_ship == i) {
				Wings[wing].special_ship = 0;
			} else if (Wings[wing].special_ship == end) {
				Wings[wing].special_ship = i;
			}

			// if not last element, move last element to position to fill gap
			if (i != end) {
				wing_objects[wing][i] = wing_objects[wing][end];
				Wings[wing].ship_index[i] = Wings[wing].ship_index[end];
				wing_bash_ship_name(buf, Wings[wing].name, i + 1);
				rename_ship(Wings[wing].ship_index[i], buf);
				// bash it again for the display name
				wing_bash_ship_name(&Ships[Wings[wing].ship_index[i]], &Wings[wing], i + 1, true);
			}

			Wings[wing].wave_count--;
			if (Wings[wing].wave_count) {
				const auto max_threshold = MAX_SHIPS_PER_WING - Wings[wing].wave_count;
				if (Wings[wing].threshold > max_threshold) {
					Wings[wing].threshold = max_threshold;
				}
			}
		}

		Ships[ship].wingnum = -1;

		if (Ships[ship].arrival_cue >= 0) {
			free_sexp2(Ships[ship].arrival_cue);
		}
		Ships[ship].arrival_cue = arrives_docked ? Locked_sexp_false : Locked_sexp_true;
	}

	missionChanged();
}
int Editor::find_free_wing()
{
	int i;

	for (i = 0; i < MAX_WINGS; i++) {
		if (!Wings[i].wave_count) {
			return i;
		}
	}

	return -1;
}
void Editor::mark_wing(int wing, LockedObjects locked)
{
	auto skip = [locked](int obj) {
		return locked == LockedObjects::Skip && Objects[obj].flags[Object::Object_Flags::Locked_from_editing];
	};

	unmark_all();
	Assert(Wings[wing].special_ship >= 0 && Wings[wing].special_ship < Wings[wing].wave_count);
	// The leader is the current object. If the leader is skipped, markObject() makes the first marked ship current.
	const int leader = wing_objects[wing][Wings[wing].special_ship];
	if (!skip(leader)) {
		setupCurrentObjectIndices(leader);
	}
	for (int i = 0; i < Wings[wing].wave_count; i++) {
		if (!skip(wing_objects[wing][i])) {
			markObject(wing_objects[wing][i]);
		}
	}
}

bool Editor::query_single_wing_marked()
{
	int i, obj;

	if (!query_valid_object(currentObject))
		return false;

	if (cur_wing == -1)
		return false;

	i = Wings[cur_wing].wave_count;
	if (numMarked != i) // does marked object count match number of ships in wing?
		return false;

	while (i--) {
		obj = wing_objects[cur_wing][i];
		if ((Objects[obj].type != OBJ_SHIP) && (Objects[obj].type != OBJ_START))
			Error(LOCATION, "Invalid objects detected in wing \"%s\"", Wings[cur_wing].name);

		//		if (Ships[Objects[obj].instance].wingnum != cur_wing)
		//			return false;
		Assert(Ships[Objects[obj].instance].wingnum == cur_wing);
		if (!(Objects[obj].flags[Object::Object_Flags::Marked])) // ensure all ships in wing.are marked
			return false;
	}

	return true;
}

bool Editor::wing_is_player_wing(int wing)
{
	if (wing < 0)
		return false;

	// Multiplayer wing check
	if (The_mission.game_type & MISSION_TYPE_MULTI) {
		if (The_mission.game_type & MISSION_TYPE_MULTI_TEAMS) {
			for (int twing : TVT_wings) {
				if (wing == twing)
					return true;
			}
		} else {
			for (int swing : Starting_wings) {
				if (wing == swing)
					return true;
			}
		}
	// Single player wing check
	} else {
		if (Player_start_shipnum >= 0 && Player_start_shipnum < MAX_SHIPS && Ships[Player_start_shipnum].objnum >= 0) {
			const int pw = Ships[Player_start_shipnum].wingnum;
			return pw >= 0 && pw == wing;
		}
	}

	return false;
}

bool Editor::wing_contains_player_start(int wing)
{
	return wing >= 0 && Player_start_shipnum >= 0 && Player_start_shipnum < MAX_SHIPS &&
		   Ships[Player_start_shipnum].objnum >= 0 && Ships[Player_start_shipnum].wingnum == wing;
}

WingNameCheck Editor::validate_wing_name(const SCP_string& new_name, int ignore_wing)
{
	WingNameCheck r{false, WingNameError::None, {}};

	if (new_name.size() >= NAME_LENGTH) {
		r.error = WingNameError::TooLong;
		r.message = "Name is too long.";
		return r;
	}

	// check for an empty name, a name beginning with '<', or a conflict with an existing
	// ship, wing, waypoint path, jump node, or target priority group
	SCP_string reason = check_name_conflict("wing", new_name.c_str(), -1, ignore_wing);
	if (!reason.empty()) {
		// the enum is coarse now (only .ok is consumed), but the message is preserved
		r.error = WingNameError::DuplicateWing;
		r.message = reason;
		return r;
	}

	r.ok = true;
	return r;
}

bool Editor::rename_wing(int wing, const SCP_string& new_name, bool rename_members)
{
	if (wing < 0 || wing >= MAX_WINGS)
		return false;
	if (Wings[wing].wave_count <= 0)
		return false;

	// renaming resets the display name, so a name that is not changing is left alone
	if (new_name == Wings[wing].name)
		return true;

	auto check = validate_wing_name(new_name, wing);
	if (!check.ok)
		return false;

	char old_name[NAME_LENGTH];
	strncpy(old_name, Wings[wing].name, NAME_LENGTH - 1);
	old_name[NAME_LENGTH - 1] = '\0';

	strncpy(Wings[wing].name, new_name.c_str(), NAME_LENGTH - 1);
	Wings[wing].name[NAME_LENGTH - 1] = '\0';

	// if this name has a hash, create a default display name
	if (get_pointer_to_first_hash_symbol(Wings[wing].name))
	{
		Wings[wing].display_name = Wings[wing].name;
		end_string_at_first_hash_symbol(Wings[wing].display_name);
		Wings[wing].flags.set(Ship::Wing_Flags::Has_display_name);
	}
	// otherwise reset the display name
	else
	{
		Wings[wing].display_name = "";
		Wings[wing].flags.remove(Ship::Wing_Flags::Has_display_name);
	}

	update_sexp_references(old_name, Wings[wing].name);
	ai_update_goal_references(sexp_ref_type::WING, old_name, Wings[wing].name);
	const int reinforcement = find_item_with_string(Reinforcements, &reinforcements::name, old_name);
	if (reinforcement >= 0) {
		strcpy_s(Reinforcements[reinforcement].name, Wings[wing].name);
	}

	if (rename_members) {
		for (int i = 0; i < Wings[wing].wave_count; ++i) {
			const int ship_idx = Wings[wing].ship_index[i];
			if (ship_idx < 0 || ship_idx >= MAX_SHIPS)
				continue;
			char buf[NAME_LENGTH];
			wing_bash_ship_name(buf, Wings[wing].name, i + 1);
			rename_ship(ship_idx, buf);
			// bash it again for the display name
			wing_bash_ship_name(&Ships[ship_idx], &Wings[wing], i + 1, true);
		}
	}

	update_custom_wing_indexes();

	missionChanged();
	updateAllViewports();
	return true;
}

} // namespace fred
} // namespace fso
