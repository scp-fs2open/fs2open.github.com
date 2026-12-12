#pragma once

#include <globalincs/pstypes.h>

class object;

void    object_moved(object *ptr);
// Calls object_moved() for each marked object, so that their docked partners move with them.
// If first_objnum is a marked object, it goes first. Give the current object here: if a docked
// partner of it is also marked, the object_moved() call of that partner then puts the current
// object back at the same place. With another order, the partner keeps the new value and the
// current object moves to the dock position of the partner.
// Returns the number of marked objects.
int     marked_objects_moved(int first_objnum = -1);
bool     query_valid_object(int index);

const char *object_name(int obj);

int get_ship_from_obj(int obj);

int get_ship_from_obj(object *objp);
