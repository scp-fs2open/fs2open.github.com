#pragma once

#include <globalincs/pstypes.h>

class object;

bool     query_valid_object(int index);

const char *object_name(int obj);

int get_ship_from_obj(int obj);

int get_ship_from_obj(object *objp);
