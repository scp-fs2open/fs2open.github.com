#include "object.h"
#include "globalincs/linklist.h"
#include "object/object.h"
#include "object/waypoint.h"
#include "ship/ship.h"
#include "jumpnode/jumpnode.h"
#include "prop/prop.h"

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
