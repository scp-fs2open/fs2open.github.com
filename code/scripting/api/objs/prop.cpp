//
//

#include "globalincs/utility.h"

#include "modelinstance.h"
#include "object.h"
#include "prop.h"
#include "propclass.h"
#include "texturemap.h"

#include "prop/prop.h"

namespace scripting::api {

//**********HANDLE: Prop
ADE_OBJ_DERIV(l_Prop, object_h, "prop", "Prop handle", l_Object);

ADE_VIRTVAR(Name,
	l_Prop,
	"string",
	"Prop name. This is the actual name of the prop. Taking the name of another prop makes that prop unreachable by its name until the name is given up again; a prop still waiting to spawn under it spawns under a generated name if the name is still taken then.",
	"string",
	"Prop name, or empty string if handle is invalid")
{
	object_h* objh = nullptr;
	const char* s = nullptr;
	if (!ade_get_args(L, "o|s", l_Prop.GetPtr(&objh), &s))
		return ade_set_error(L, "s", "");

	if (!objh->isValid())
		return ade_set_error(L, "s", "");

	prop* propp = prop_id_lookup(objh->objp()->instance);

	if (ADE_SETTING_VAR && s != nullptr) {
		char new_name[NAME_LENGTH];
		SCP_truncate_copy(new_name, s);

		int propnum = objh->objp()->instance;
		int prop_entry_index = prop_registry_get_index_of(propnum);
		auto name_entry = prop_registry_get(new_name);

		if (name_entry != nullptr && name_entry->status != PropStatus::EXITED && name_entry->propnum != propnum) {
			mprintf(("Prop name '%s' moves from another prop, which can't be found by it until this prop gives it up\n", new_name));
		}

		// need to update the prop registry too
		if (prop_entry_index >= 0)
			prop_registry_rename(prop_entry_index, new_name, true);

		strcpy_s(propp->prop_name, new_name);
	}

	return ade_set_args(L, "s", propp->prop_name);
}

ADE_VIRTVAR(Class,
	l_Prop,
	"propclass",
	"Prop class",
	"propclass",
	"Prop class, or invalid propclass handle if prop handle is invalid")
{
	object_h* objh = nullptr;
	int idx = -1;
	if (!ade_get_args(L, "o|o", l_Prop.GetPtr(&objh), l_Propclass.Get(&idx)))
		return ade_set_error(L, "o", l_Propclass.Set(-1));

	if (!objh->isValid())
		return ade_set_error(L, "o", l_Propclass.Set(-1));

	prop* propp = prop_id_lookup(objh->objp()->instance);

	if (ADE_SETTING_VAR && SCP_vector_inbounds(Prop_info, idx)) {
		change_prop_type(objh->objp()->instance, idx);
	}

	if (propp->prop_info_index < 0)
		return ade_set_error(L, "o", l_Propclass.Set(-1));

	return ade_set_args(L, "o", l_Propclass.Set(propp->prop_info_index));
}

ADE_VIRTVAR(Textures,
	l_Prop,
	"modelinstancetextures",
	"Gets prop textures.  Assigning another instance's Textures or TextureMaps makes this prop share those replacement textures; both must use the same model.",
	"modelinstancetextures",
	"Prop textures, or invalid proptextures handle if prop handle is invalid")
{
	object_h* dh = nullptr;
	if (!ade_get_args(L, "o", l_Prop.GetPtr(&dh)))
		return ade_set_error(L, "o", l_ModelInstanceTextures.Set(modelinstance_h()));

	if (!dh->isValid())
		return ade_set_error(L, "o", l_ModelInstanceTextures.Set(modelinstance_h()));

	prop* propp = prop_id_lookup(dh->objp()->instance);

	polymodel_instance* dest = model_get_instance(propp->model_instance_num);

	if (ADE_SETTING_VAR)
	{
		auto src = get_texture_source_instance(L, 2);
		if (src != nullptr)
			model_instance_share_replacement_textures(L, dest, src);
	}

	return ade_set_args(L, "o", l_ModelInstanceTextures.Set(modelinstance_h(dest)));
}

ADE_VIRTVAR(TextureMaps,
	l_Prop,
	"modelinstancetexturemaps",
	"Gets the prop's materials.  Assigning another instance's Textures or TextureMaps makes this prop share those replacement textures; both must use the same model.",
	"modelinstancetexturemaps",
	"Array of the prop's materials, or invalid modelinstancetexturemaps handle if prop handle is invalid")
{
	object_h* dh = nullptr;
	if (!ade_get_args(L, "o", l_Prop.GetPtr(&dh)))
		return ade_set_error(L, "o", l_ModelInstanceTextureMaps.Set(modelinstance_h()));

	if (!dh->isValid())
		return ade_set_error(L, "o", l_ModelInstanceTextureMaps.Set(modelinstance_h()));

	prop* propp = prop_id_lookup(dh->objp()->instance);

	polymodel_instance* dest = model_get_instance(propp->model_instance_num);

	if (ADE_SETTING_VAR)
	{
		auto src = get_texture_source_instance(L, 2);
		if (src != nullptr)
			model_instance_share_replacement_textures(L, dest, src);
	}

	return ade_set_args(L, "o", l_ModelInstanceTextureMaps.Set(modelinstance_h(dest)));
}

} // namespace scripting::api
