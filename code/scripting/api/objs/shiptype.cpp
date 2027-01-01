//
//

#include "shiptype.h"
#include "ship/ship.h"

extern bool Ships_inited;

namespace scripting {
namespace api {

//**********HANDLE: Shiptype
ADE_OBJ(l_Shiptype, int, "shiptype", "Ship type handle");
ADE_OBJ_VALIDATOR(l_Shiptype, idx, Ship_types.in_bounds(idx));

ADE_VIRTVAR(Name, l_Shiptype, nullptr, "Ship type name", "string", "Ship type name, or empty string if handle is invalid")
{
	if(!Ships_inited)
		return ade_set_error(L, "s", "");

	int idx = 0;
	if(!ade_get_args(L, "o", l_Shiptype.Get(&idx)))
		return ade_set_error(L, "s", "");

	if(idx < 0 || idx >= (int)Ship_types.size())
		return ade_set_error(L, "s", "");

	if (ADE_SETTING_VAR)
		LuaError(L, "This property is read-only!");

	return ade_set_args(L, "s", Ship_types[idx].name);
}

}
}
