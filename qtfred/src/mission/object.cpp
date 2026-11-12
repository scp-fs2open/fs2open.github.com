#include "object.h"
#include "globalincs/linklist.h"
#include "object/object.h"
#include "object/waypoint.h"
#include "object/objectdock.h"
#include "ship/ship.h"
#include "jumpnode/jumpnode.h"
#include "prop/prop.h"

void object_moved(object *objp)
{
	if (objp->type == OBJ_WAYPOINT)
	{
		waypoint *wpt = find_waypoint_with_instance(objp->instance);
		Assert(wpt != NULL);
		wpt->set_pos(&objp->pos);
	}

	if ((objp->type == OBJ_SHIP) || (objp->type == OBJ_START)) // do we have a ship?
	{
		// reset the already-handled flag (inefficient, but it's FRED, so who cares)
		for (int i = 0; i < MAX_OBJECTS; i++)
			Objects[i].flags.remove(Object::Object_Flags::Docked_already_handled);

		// move all docked objects docked to me
		dock_move_docked_objects(objp);
	}
}

int marked_objects_moved(int first_objnum)
{
	object* first = nullptr;
	if (first_objnum >= 0 && first_objnum < MAX_OBJECTS && Objects[first_objnum].type != OBJ_NONE &&
		Objects[first_objnum].flags[Object::Object_Flags::Marked]) {
		first = &Objects[first_objnum];
		object_moved(first);
	}

	int count = (first != nullptr) ? 1 : 0;
	for (auto objp = GET_FIRST(&obj_used_list); objp != END_OF_LIST(&obj_used_list); objp = GET_NEXT(objp)) {
		if (objp != first && objp->flags[Object::Object_Flags::Marked]) {
			object_moved(objp);
			count++;
		}
	}
	return count;
}

bool query_valid_object(int index)
{
	bool obj_found = false;
	object *ptr;

	if (index < 0 || index >= MAX_OBJECTS || Objects[index].type == OBJ_NONE)
		return false;

	ptr = GET_FIRST(&obj_used_list);
	while (ptr != END_OF_LIST(&obj_used_list)) {
		Assert(ptr->type != OBJ_NONE);
		if (OBJ_INDEX(ptr) == index)
			obj_found = true;

		ptr = GET_NEXT(ptr);
	}

	Assert(obj_found);  // just to make sure it's in the list like it should be.
	return true;
}



const char* object_name(int obj) {
	static char text[80];

	if (!query_valid_object(obj))
		return "*none*";

	switch (Objects[obj].type) {
	case OBJ_SHIP:
	case OBJ_START:
		return Ships[Objects[obj].instance].ship_name;

	case OBJ_WAYPOINT:
		waypoint_stuff_name(text, Objects[obj].instance);
		return text;

	case OBJ_JUMP_NODE: {
		const CJumpNode* jnp = jumpnode_get_by_objnum(obj);
		if (jnp != nullptr)
			return jnp->GetName();
		break;
	}

	case OBJ_PROP: {
		int idx = Objects[obj].instance;
		if (idx >= 0 && idx < (int)Props.size() && Props[idx].has_value())
			return Props[idx]->prop_name;
		break;
	}
	}

	return "*unknown*";
}
int get_ship_from_obj(int obj) {
	Assertion(query_valid_object(obj), "Invalid object index detected!");

	return get_ship_from_obj(&Objects[obj]);
}
int get_ship_from_obj(object* objp) {
	if ((objp->type == OBJ_SHIP) || (objp->type == OBJ_START))
		return objp->instance;

	Int3();
	return 0;
}
