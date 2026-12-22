//
//

#include "model.h"
#include "model/modelmaterial.h"
#include "modelinstance.h"
#include "object.h"
#include "starfield/starfield.h"
#include "vecmath.h"
#include "texture.h"
#include "texturemap.h"

namespace scripting {
namespace api {

//**********HANDLE: modelinstancetextures (compatible with preceding shiptextures)
ADE_OBJ(l_ModelInstanceTextures, modelinstance_h, "modelinstancetextures", "Flat array of textures for one model instance.  It has the same layout as the model's \"textures\" handle.  Reads return the instance's replacement texture for that slot if one is set, otherwise the model's texture.  Writes set a replacement texture on this instance only.  The TextureMaps array exposes the same slots, grouped per material, as texture_map handles.");

ADE_FUNC(__len, l_ModelInstanceTextures, nullptr, "Number of texture slots on the model instance, i.e. the number of materials multiplied by " SCP_TOKEN_TO_STR(TM_NUM_TYPES), "number", "Number of texture slots, or 0 if handle is invalid")
{
	modelinstance_h *mih = nullptr;
	if(!ade_get_args(L, "o", l_ModelInstanceTextures.GetPtr(&mih)))
		return ade_set_error(L, "i", 0);

	if(!mih->isValid())
		return ade_set_error(L, "i", 0);

	polymodel *pm = model_get(mih->Get()->model_num);

	if(pm == nullptr)
		return ade_set_error(L, "i", 0);

	return ade_set_args(L, "i", pm->n_textures*TM_NUM_TYPES);
}

ADE_INDEXER(l_ModelInstanceTextures, "number/string IndexOrTextureFilename", "Gets or sets a texture slot.  A number is a 1-based index into the flat array (see the \"modelinstancetextures\" handle description for the layout).  A string is matched first against the filenames of this instance's replacement textures, then against the filename of every slot on every material of the model, and then against the textures loaded from the model file.  Set a slot to nil or an invalid texture handle to clear its replacement.  Setting a base map also clears the other maps that an earlier replacement material set for that material.  Assign the invisible texture (see gr.loadTexture) to make the slot draw nothing; reading such a slot returns the invisible texture.", "texture", "Texture, or invalid texture handle if the handle is invalid or the index/name does not match")
{
	modelinstance_h *mih = nullptr;
	const char* s = nullptr;
	texture_h* tdx = nullptr;
	if (!ade_get_args(L, "os|o", l_ModelInstanceTextures.GetPtr(&mih), &s, l_Texture.GetPtr(&tdx)))
		return ade_set_error(L, "o", l_Texture.Set(texture_h()));

	if (!mih->isValid() || s == nullptr)
		return ade_set_error(L, "o", l_Texture.Set(texture_h()));

	polymodel_instance *pmi = mih->Get();
	polymodel *pm = model_get(pmi->model_num);
	int final_index = model_instance_find_texture_slot(pmi, pm, s);

	if (final_index < 0)
	{
		final_index = atoi(s) - 1;	//Lua->FS2

		if (final_index < 0 || final_index >= TM_NUM_TYPES*pm->n_textures)
			return ade_set_error(L, "o", l_Texture.Set(texture_h()));
	}

	if (ADE_SETTING_VAR) {
		if (pmi->texture_replace == nullptr) {
			pmi->texture_replace = std::make_shared<model_texture_replace>();
		}

		// nil or an invalid texture handle clears the replacement
		if (tdx != nullptr || lua_isnil(L, 3)) {
			// a new base map also removes the other maps of an earlier replacement material
			texture_material_apply_replacement(*pmi->texture_replace, final_index / TM_NUM_TYPES, final_index % TM_NUM_TYPES, nullptr, tdx != nullptr ? tdx->handle : -1);
		}
	}

	// a replacement material removed this map, so the slot draws nothing
	if (pmi->texture_replace != nullptr && (*pmi->texture_replace)[final_index] == REPLACE_WITH_NO_MAP)
		return ade_set_args(L, "o", l_Texture.Set(texture_h(REPLACE_WITH_INVISIBLE)));

	if (pmi->texture_replace != nullptr && ((*pmi->texture_replace)[final_index] >= 0 || (*pmi->texture_replace)[final_index] == REPLACE_WITH_INVISIBLE))
		return ade_set_args(L, "o", l_Texture.Set(texture_h((*pmi->texture_replace)[final_index])));
	else
		return ade_set_args(L, "o", l_Texture.Set(texture_h(model_slot_texture(pm->maps[final_index / TM_NUM_TYPES], final_index % TM_NUM_TYPES))));
}


ADE_OBJ(l_ModelInstance, modelinstance_h, "model_instance", "Model instance handle");

int model_instance_owner_signature(int pmi_id)
{
	if (!model_instance_exists(pmi_id))
		return -1;

	int objnum = model_get_instance(pmi_id)->objnum;
	return (objnum >= 0) ? Objects[objnum].signature : -1;
}

polymodel_instance *get_texture_source_instance(lua_State *L, int stack_pos)
{
	for (const auto *handle_type : { &l_ModelInstanceTextures, &l_ModelInstanceTextureMaps })
	{
		if (luacpp::convert::ade_odata_is_userdata_type(L, stack_pos, *handle_type))
		{
			modelinstance_h mih;
			if (!luacpp::convert::popValue(L, handle_type->Get(&mih), stack_pos, false))
				return nullptr;

			return mih.Get();
		}
	}

	LuaError(L, "Replacement textures can only be shared from another instance's Textures or TextureMaps");
	return nullptr;
}

void model_instance_share_replacement_textures(lua_State *L, polymodel_instance *dest, polymodel_instance *src)
{
	if (dest == src)
		return;

	if (dest->model_num != src->model_num)
	{
		LuaError(L, "Replacement textures can only be shared between instances of the same model");
		return;
	}

	// create the array on the source if it has none yet, so that later changes on either side are shared
	if (src->texture_replace == nullptr)
		src->texture_replace = std::make_shared<model_texture_replace>();

	dest->texture_replace = src->texture_replace;
}

modelinstance_h::modelinstance_h(int pmi_id)
	: _pmi_id(pmi_id), _owner_sig(model_instance_owner_signature(pmi_id)),
	  _model_num(model_instance_exists(pmi_id) ? model_get_instance(pmi_id)->model_num : -1)
{}
modelinstance_h::modelinstance_h(polymodel_instance *pmi)
	: modelinstance_h(pmi ? pmi->id : -1)
{}
modelinstance_h::modelinstance_h()
	: _pmi_id(-1), _owner_sig(-1), _model_num(-1)
{}
polymodel_instance *modelinstance_h::Get() const
{
	return isValid() ? model_get_instance(_pmi_id) : nullptr;
}
int modelinstance_h::GetID() const
{
	return isValid() ? _pmi_id : -1;
}
polymodel *modelinstance_h::GetModel() const
{
	return isValid() ? model_get(_model_num) : nullptr;
}
int modelinstance_h::GetModelID() const
{
	return isValid() ? _model_num : -1;
}
bool modelinstance_h::isValid() const
{
	return model_instance_exists(_pmi_id)
		&& model_instance_owner_signature(_pmi_id) == _owner_sig
		&& model_get_instance(_pmi_id)->model_num == _model_num;
}


ADE_OBJ(l_SubmodelInstance, submodelinstance_h, "submodel_instance", "Submodel instance handle");

submodelinstance_h::submodelinstance_h(int pmi_id, int submodel_num)
	: _pmi_id(pmi_id), _submodel_num(submodel_num), _owner_sig(model_instance_owner_signature(pmi_id)),
	  _model_num(model_instance_exists(pmi_id) ? model_get_instance(pmi_id)->model_num : -1)
{}
submodelinstance_h::submodelinstance_h(polymodel_instance *pmi, int submodel_num)
	: submodelinstance_h(pmi ? pmi->id : -1, submodel_num)
{}
submodelinstance_h::submodelinstance_h()
	: _pmi_id(-1), _submodel_num(-1), _owner_sig(-1), _model_num(-1)
{}
polymodel_instance *submodelinstance_h::GetModelInstance() const
{
	return isValid() ? model_get_instance(_pmi_id) : nullptr;
}
int submodelinstance_h::GetModelInstanceID() const
{
	return isValid() ? _pmi_id : -1;
}
submodel_instance *submodelinstance_h::Get() const
{
	return isValid() ? &model_get_instance(_pmi_id)->submodel[_submodel_num] : nullptr;
}
polymodel *submodelinstance_h::GetModel() const
{
	return isValid() ? model_get(_model_num) : nullptr;
}
int submodelinstance_h::GetModelID() const
{
	return isValid() ? _model_num : -1;
}
bsp_info *submodelinstance_h::GetSubmodel() const
{
	return isValid() ? &model_get(_model_num)->submodel[_submodel_num] : nullptr;
}
int submodelinstance_h::GetSubmodelIndex() const
{
	return isValid() ? _submodel_num : -1;
}
bool submodelinstance_h::isValid() const
{
	return _submodel_num >= 0 && model_instance_exists(_pmi_id)
		&& model_instance_owner_signature(_pmi_id) == _owner_sig
		&& model_get_instance(_pmi_id)->model_num == _model_num
		&& _submodel_num < model_get(_model_num)->n_models;
}


ADE_FUNC(__eq, l_ModelInstance, "model_instance, model_instance", "Checks if two model instance handles refer to the same model instance", "boolean", "True if model instances are equal")
{
	modelinstance_h* mih1 = nullptr;
	modelinstance_h* mih2 = nullptr;

	if (!ade_get_args(L, "oo", l_ModelInstance.GetPtr(&mih1), l_ModelInstance.GetPtr(&mih2)))
		return ADE_RETURN_NIL;

	if (mih1->GetID() == mih2->GetID())
		return ADE_RETURN_TRUE;

	return ADE_RETURN_FALSE;
}

ADE_FUNC(__eq, l_SubmodelInstance, "submodel_instance, submodel_instance", "Checks if two submodel instance handles refer to the same submodel instance", "boolean", "True if submodel instances are equal")
{
	submodelinstance_h* smih1 = nullptr;
	submodelinstance_h* smih2 = nullptr;

	if (!ade_get_args(L, "oo", l_SubmodelInstance.GetPtr(&smih1), l_SubmodelInstance.GetPtr(&smih2)))
		return ADE_RETURN_NIL;

	if (smih1->GetModelInstanceID() == smih2->GetModelInstanceID() && smih1->GetSubmodelIndex() == smih2->GetSubmodelIndex())
		return ADE_RETURN_TRUE;

	return ADE_RETURN_FALSE;
}

ADE_FUNC(getModel, l_ModelInstance, nullptr, "Returns the model used by this instance", "model", "A model")
{
	modelinstance_h *mih = nullptr;
	if (!ade_get_args(L, "o", l_ModelInstance.GetPtr(&mih)))
		return ade_set_error(L, "o", l_Model.Set(model_h()));

	auto pmi = mih->Get();
	if (pmi == nullptr)
		return ade_set_error(L, "o", l_Model.Set(model_h()));

	return ade_set_args(L, "o", l_Model.Set(model_h(pmi->model_num)));
}

ADE_FUNC(getObject, l_ModelInstance, nullptr, "Returns the object that this instance refers to", "object", "An object")
{
	modelinstance_h *mih = nullptr;
	if (!ade_get_args(L, "o", l_ModelInstance.GetPtr(&mih)))
		return ade_set_error(L, "o", l_Object.Set(object_h()));

	auto pmi = mih->Get();
	if (pmi == nullptr || pmi->objnum < 0)
		return ade_set_error(L, "o", l_Object.Set(object_h()));

	return ade_set_object_with_breed(L, pmi->objnum);
}

ADE_VIRTVAR(Textures, l_ModelInstance, "modelinstancetextures", "Gets model instance textures.  Assigning another instance's Textures or TextureMaps makes this instance share those replacement textures; both must use the same model.", "modelinstancetextures", "Model instance textures, or invalid modelinstancetextures handle if modelinstance handle is invalid")
{
	modelinstance_h *dh = nullptr;
	if(!ade_get_args(L, "o", l_ModelInstance.GetPtr(&dh)))
		return ade_set_error(L, "o", l_ModelInstanceTextures.Set(modelinstance_h()));

	if(!dh->isValid())
		return ade_set_error(L, "o", l_ModelInstanceTextures.Set(modelinstance_h()));

	if(ADE_SETTING_VAR)
	{
		auto src = get_texture_source_instance(L, 2);
		if (src != nullptr)
			model_instance_share_replacement_textures(L, dh->Get(), src);
	}

	return ade_set_args(L, "o", l_ModelInstanceTextures.Set(modelinstance_h(dh->Get())));
}

ADE_FUNC(replaceTexture, l_ModelInstance, "string OldTexture, string NewTexture", "Replaces a texture of this model instance, as the replace-texture SEXP does.  OldTexture is the name of the texture in the model.  NewTexture is the name of an image, the name of a material from a .mat file, or \"invisible\".  A material replaces all maps of the texture, and its animation starts immediately, except the patterns that have +Autostart: no.  If the engine cannot find NewTexture, the replacement is cleared.", "boolean", "true if the model has a texture with the name OldTexture, false otherwise or if the handle is invalid")
{
	modelinstance_h *mih = nullptr;
	const char *old_name = nullptr;
	const char *new_name = nullptr;
	if (!ade_get_args(L, "oss", l_ModelInstance.GetPtr(&mih), &old_name, &new_name))
		return ADE_RETURN_FALSE;

	if (!mih->isValid())
		return ADE_RETURN_FALSE;

	if (!modelinstance_replace_active_texture(mih->Get(), old_name, new_name))
		return ADE_RETURN_FALSE;

	// the environment map shows the skybox
	if (mih->GetID() == Nmodel_instance_num)
		stars_invalidate_environment_map();

	return ADE_RETURN_TRUE;
}

ADE_FUNC(triggerMaterialAnimation, l_ModelInstance, "string Texture", "Starts the material animation of a texture from the beginning.  The +Scalar lines of a .mat file define this animation.  This also starts the patterns that have +Autostart: no.  The frames of animated image files do not change.  Texture is the name of the texture in the model, also if a replacement is active.", "boolean", "true if the model has a texture with this name, false otherwise or if the handle is invalid")
{
	modelinstance_h *mih = nullptr;
	const char *name = nullptr;
	if (!ade_get_args(L, "os", l_ModelInstance.GetPtr(&mih), &name))
		return ADE_RETURN_FALSE;

	if (!mih->isValid())
		return ADE_RETURN_FALSE;

	return ade_set_args(L, "b", modelinstance_trigger_material_animation(mih->Get(), name));
}

// Apply a change to the material of a model instance, and push the boolean return value
static int change_material(lua_State* L, const modelinstance_h* mih, const texture_material_change& change)
{
	if (!mih->isValid())
		return ADE_RETURN_FALSE;

	SCP_string error;
	if (!modelinstance_change_material(mih->Get(), change, error)) {
		mprintf(("Cannot change the material of texture '%s'. %s\n", change.texture.c_str(), error.c_str()));
		return ADE_RETURN_FALSE;
	}

	// the environment map shows the skybox
	if (mih->GetID() == Nmodel_instance_num)
		stars_invalidate_environment_map();

	return ADE_RETURN_TRUE;
}

ADE_FUNC(setMaterialMap, l_ModelInstance, "string Texture, string Slot, string Image", "Changes one map of a material to a different image.  The change affects only this model instance.  Texture is the name of the texture in the model, also if a replacement is active.  Slot is Diffuse, Glow, Specular, Normal, Height, Misc, Reflect, or AO.  Use \"invisible\" as the image to remove the map.", "boolean", "true if the material changed, false otherwise or if the handle is invalid.  The log has the reason.")
{
	modelinstance_h *mih = nullptr;
	const char *texture = nullptr;
	const char *slot = nullptr;
	const char *image = nullptr;
	if (!ade_get_args(L, "osss", l_ModelInstance.GetPtr(&mih), &texture, &slot, &image))
		return ADE_RETURN_FALSE;

	texture_material_change change;
	change.kind = texture_material_change::Kind::Map;
	change.texture = texture;
	change.slot = texture_material_slot_lookup(slot);
	if (stricmp(image, "invisible") != 0)
		change.value.file = image;

	return change_material(L, mih, change);
}

ADE_FUNC(setMaterialColor, l_ModelInstance, "string Texture, string Slot, number Red, number Green, number Blue, [number Alpha]", "Changes one map of a material to a single color.  The change affects only this model instance.  Texture is the name of the texture in the model, also if a replacement is active.  Slot is Diffuse, Glow, Specular, Normal, Height, Misc, Reflect, or AO.  Normal and Misc cannot have a color.  All values are in the range 0 to 1.  Alpha is the opacity for Diffuse (default 1) or the gloss for Reflect (default 0.6).  The other slots ignore it.", "boolean", "true if the material changed, false otherwise or if the handle is invalid.  The log has the reason.")
{
	modelinstance_h *mih = nullptr;
	const char *texture = nullptr;
	const char *slot = nullptr;
	vec3d color = vmd_zero_vector;
	float alpha = -1.0f;
	if (!ade_get_args(L, "ossfff|f", l_ModelInstance.GetPtr(&mih), &texture, &slot, &color.xyz.x, &color.xyz.y, &color.xyz.z, &alpha))
		return ADE_RETURN_FALSE;

	texture_material_change change;
	change.kind = texture_material_change::Kind::Color;
	change.texture = texture;
	change.slot = texture_material_slot_lookup(slot);
	change.value.color = color;
	if (alpha >= 0.0f)
		change.value.alpha = change.value.gloss = alpha;

	return change_material(L, mih, change);
}

ADE_FUNC(setMaterialScalar, l_ModelInstance, "string Texture, string Slot, string Pattern, [number FPS = 60, boolean Loop = true, boolean Autostart = true]", "Changes the scalar pattern of one map of a material, as the +Scalar, +FPS, +Loop, and +Autostart lines of a .mat file do.  The change affects only this model instance.  Texture is the name of the texture in the model, also if a replacement is active.  Slot is Diffuse, Glow, Specular, Normal, Height, Misc, Reflect, or AO.  An empty pattern removes the pattern.", "boolean", "true if the material changed, false otherwise or if the handle is invalid.  The log has the reason.")
{
	modelinstance_h *mih = nullptr;
	const char *texture = nullptr;
	const char *slot = nullptr;
	const char *pattern = nullptr;
	texture_material_change change;
	auto& scalar = change.value.scalar;
	if (!ade_get_args(L, "osss|fbb", l_ModelInstance.GetPtr(&mih), &texture, &slot, &pattern, &scalar.fps, &scalar.loop, &scalar.autostart))
		return ADE_RETURN_FALSE;

	change.kind = texture_material_change::Kind::Scalar;
	change.texture = texture;
	change.slot = texture_material_slot_lookup(slot);
	scalar.pattern = pattern;
	SCP_tolower(scalar.pattern);

	return change_material(L, mih, change);
}

ADE_FUNC(setMaterialGlow, l_ModelInstance, "string Texture, number Intensity, [number SrgbMultiplier = 3]", "Changes the brightness of the glow map of a material, as the +Intensity and +SrgbMultiplier lines of a .mat file do.  The change affects only this model instance.  Texture is the name of the texture in the model, also if a replacement is active.", "boolean", "true if the material changed, false otherwise or if the handle is invalid.  The log has the reason.")
{
	modelinstance_h *mih = nullptr;
	const char *texture = nullptr;
	texture_material_change change;
	auto& glow = change.value.glow;
	if (!ade_get_args(L, "osf|f", l_ModelInstance.GetPtr(&mih), &texture, &glow.intensity, &glow.srgb_multiplier))
		return ADE_RETURN_FALSE;

	change.kind = texture_material_change::Kind::Glow;
	change.texture = texture;
	change.slot = TM_GLOW_TYPE;

	return change_material(L, mih, change);
}

ADE_VIRTVAR(TextureMaps, l_ModelInstance, "modelinstancetexturemaps", "Gets the model instance's materials.  Assigning another instance's Textures or TextureMaps makes this instance share those replacement textures; both must use the same model.", "modelinstancetexturemaps", "Array of the model instance's materials, or invalid modelinstancetexturemaps handle if modelinstance handle is invalid")
{
	modelinstance_h *dh = nullptr;
	if(!ade_get_args(L, "o", l_ModelInstance.GetPtr(&dh)))
		return ade_set_error(L, "o", l_ModelInstanceTextureMaps.Set(modelinstance_h()));

	if(!dh->isValid())
		return ade_set_error(L, "o", l_ModelInstanceTextureMaps.Set(modelinstance_h()));

	if(ADE_SETTING_VAR)
	{
		auto src = get_texture_source_instance(L, 2);
		if (src != nullptr)
			model_instance_share_replacement_textures(L, dh->Get(), src);
	}

	return ade_set_args(L, "o", l_ModelInstanceTextureMaps.Set(modelinstance_h(dh->Get())));
}

ADE_VIRTVAR(SubmodelInstances, l_ModelInstance, nullptr, "Submodel instances", "submodel_instances", "Model submodel instances, or an invalid modelsubmodelinstances handle if the model instance handle is invalid")
{
	modelinstance_h *mih = nullptr;
	if (!ade_get_args(L, "o", l_ModelInstance.GetPtr(&mih)))
		return ade_set_error(L, "o", l_ModelSubmodelInstances.Set(modelsubmodelinstances_h()));

	auto pmi = mih->Get();
	if (!pmi)
		return ade_set_error(L, "o", l_ModelSubmodelInstances.Set(modelsubmodelinstances_h()));

	if (ADE_SETTING_VAR)
		LuaError(L, "Attempt to use Incomplete Feature: submodel instance copy");

	return ade_set_args(L, "o", l_ModelSubmodelInstances.Set(modelsubmodelinstances_h(pmi)));
}

ADE_FUNC(getModelInstance, l_SubmodelInstance, nullptr, "Gets the model instance of this submodel", "model_instance", "A model instancve")
{
	submodelinstance_h* smih = nullptr;
	if (!ade_get_args(L, "o", l_SubmodelInstance.GetPtr(&smih)))
		return ade_set_error(L, "o", l_ModelInstance.Set(modelinstance_h()));

	if (!smih->isValid())
		return ade_set_error(L, "o", l_ModelInstance.Set(modelinstance_h()));

	return ade_set_args(L, "o", l_ModelInstance.Set(modelinstance_h(smih->GetModelInstance())));
}

ADE_FUNC(getSubmodel, l_SubmodelInstance, nullptr, "Gets the submodel of this instance", "submodel", "A submodel")
{
	submodelinstance_h* smih = nullptr;
	if (!ade_get_args(L, "o", l_SubmodelInstance.GetPtr(&smih)))
		return ade_set_error(L, "o", l_Submodel.Set(submodel_h()));

	if (!smih->isValid())
		return ade_set_error(L, "o", l_Submodel.Set(submodel_h()));

	return ade_set_args(L, "o", l_Submodel.Set(submodel_h(smih->GetModel(), smih->GetSubmodelIndex())));
}

ADE_VIRTVAR(Orientation, l_SubmodelInstance, "orientation", "Gets or sets the submodel instance orientation", "orientation", "Orientation, or identity orientation if handle is not valid")
{
	submodelinstance_h *smih = nullptr;
	matrix_h *mh = nullptr;
	if (!ade_get_args(L, "o|o", l_SubmodelInstance.GetPtr(&smih), l_Matrix.GetPtr(&mh)))
		return ade_set_error(L, "o", l_Matrix.Set(matrix_h()));

	if (!smih->isValid())
		return ade_set_error(L, "o", l_Matrix.Set(matrix_h()));

	auto smi = smih->Get();
	if (smi == nullptr)
		return ade_set_error(L, "o", l_Matrix.Set(matrix_h()));

	if (ADE_SETTING_VAR && mh != nullptr)
	{
		smi->canonical_orient = *mh->GetMatrix();
		// the per-frame snapshot skips submodels that can't move
		if (!smih->GetSubmodel()->flags[Model::Submodel_flags::Can_move])
			smi->canonical_prev_orient = smi->canonical_orient;

		float angle = 0.0f;
		vm_closest_angle_to_matrix(&smi->canonical_orient, &smih->GetSubmodel()->rotation_axis, &angle);

		smi->cur_angle = angle;
		smi->turret_idle_angle = angle;
	}

	return ade_set_args(L, "o", l_Matrix.Set(matrix_h(&smi->canonical_orient)));
}

ADE_VIRTVAR(TranslationOffset,
	l_SubmodelInstance,
	"vector",
	"Gets or sets the translated submodel instance offset.  This is relative to the existing submodel offset to its parent; a non-translated submodel will have a TranslationOffset of zero.",
	"vector",
	"Offset, or zero vector if handle is not valid")
{
	submodelinstance_h *smih = nullptr;
	vec3d *vec = nullptr;
	if (!ade_get_args(L, "o|o", l_SubmodelInstance.GetPtr(&smih), l_Vector.GetPtr(&vec)))
		return ade_set_error(L, "o", l_Vector.Set(vmd_zero_vector));

	if (!smih->isValid())
		return ade_set_error(L, "o", l_Vector.Set(vmd_zero_vector));

	if (ADE_SETTING_VAR && vec != nullptr)
	{
		auto smi = smih->Get();

		smi->canonical_offset = *vec;
		// the per-frame snapshot skips submodels that can't move
		if (!smih->GetSubmodel()->flags[Model::Submodel_flags::Can_move])
			smi->canonical_prev_offset = smi->canonical_offset;

		smi->cur_offset = vm_vec_mag(vec);
	}

	return ade_set_args(L, "o", l_Vector.Set(smih->Get()->canonical_offset));
}

ADE_FUNC(findWorldPoint, l_SubmodelInstance, "vector", "Calculates the world coordinates of a point in a submodel's frame of reference", "vector", "Point, or empty vector if handle is not valid")
{
	submodelinstance_h *smih = nullptr;
	vec3d pnt = vmd_zero_vector, outpnt;
	if (!ade_get_args(L, "oo", l_SubmodelInstance.GetPtr(&smih), l_Vector.Get(&pnt)))
		return ade_set_error(L, "o", l_Vector.Set(vmd_zero_vector));

	if (!smih->isValid())
		return ade_set_error(L, "o", l_Vector.Set(vmd_zero_vector));

	auto pmi = smih->GetModelInstance();
	if (pmi->objnum < 0)
		return ade_set_error(L, "o", l_Vector.Set(vmd_zero_vector));
	auto objp = &Objects[pmi->objnum];

	model_instance_local_to_global_point(&outpnt, &pnt, pmi->id, smih->GetSubmodelIndex(), &objp->orient, &objp->pos);
	return ade_set_args(L, "o", l_Vector.Set(outpnt));
}

ADE_FUNC(findWorldDir, l_SubmodelInstance, "vector", "Calculates the world direction of a vector in a submodel's frame of reference", "vector", "Vector, or empty vector if handle is not valid")
{
	submodelinstance_h *smih = nullptr;
	vec3d dir = vmd_zero_vector, outdir;
	if (!ade_get_args(L, "oo", l_SubmodelInstance.GetPtr(&smih), l_Vector.Get(&dir)))
		return ade_set_error(L, "o", l_Vector.Set(vmd_zero_vector));

	if (!smih->isValid())
		return ade_set_error(L, "o", l_Vector.Set(vmd_zero_vector));

	auto pmi = smih->GetModelInstance();
	if (pmi->objnum < 0)
		return ade_set_error(L, "o", l_Vector.Set(vmd_zero_vector));
	auto objp = &Objects[pmi->objnum];

	model_instance_local_to_global_dir(&outdir, &dir, smih->GetModel(), pmi, smih->GetSubmodelIndex(), &objp->orient);
	return ade_set_args(L, "o", l_Vector.Set(outdir));
}

bool findObjectPointAndOrientationSub(lua_State *L, bool use_object, vec3d *outpnt, matrix *outorient)
{
	submodelinstance_h *smih = nullptr;
	vec3d local_pnt = vmd_zero_vector;
	matrix_h *local_orient = nullptr;
	if (!ade_get_args(L, "ooo", l_SubmodelInstance.GetPtr(&smih), l_Vector.Get(&local_pnt), l_Matrix.GetPtr(&local_orient)))
		return false;

	if (!smih->isValid())
		return false;

	auto pmi = smih->GetModelInstance();
	if (pmi->objnum < 0)
		return false;
	auto objp = &Objects[pmi->objnum];

	model_instance_local_to_global_point_orient(outpnt, outorient, &local_pnt, local_orient->GetMatrix(), smih->GetModel(), pmi, smih->GetSubmodelIndex(), use_object ? &objp->orient : nullptr, use_object ? &objp->pos : nullptr);
	return true;
}

ADE_FUNC(findObjectPointAndOrientation, l_SubmodelInstance, "vector, orientation", "Calculates the coordinates and orientation, in an object's frame of reference, of a point and orientation in a submodel's frame of reference", "vector, orientation", "Vector and orientation, or empty values if a handle is invalid")
{
	vec3d pnt;
	matrix orient;

	if (!findObjectPointAndOrientationSub(L, false, &pnt, &orient))
		return ade_set_error(L, "oo", l_Vector.Set(vmd_zero_vector), l_Matrix.Set(matrix_h(&vmd_zero_matrix)));

	return ade_set_args(L, "oo", l_Vector.Set(pnt), l_Matrix.Set(matrix_h(&orient)));
}

ADE_FUNC(findWorldPointAndOrientation, l_SubmodelInstance, "vector, orientation", "Calculates the world coordinates and orientation of a point and orientation in a submodel's frame of reference", "vector, orientation", "Vector and orientation, or empty values if a handle is invalid")
{
	vec3d pnt;
	matrix orient;

	if (!findObjectPointAndOrientationSub(L, true, &pnt, &orient))
		return ade_set_error(L, "oo", l_Vector.Set(vmd_zero_vector), l_Matrix.Set(matrix_h(&vmd_zero_matrix)));

	return ade_set_args(L, "oo", l_Vector.Set(pnt), l_Matrix.Set(matrix_h(&orient)));
}

ADE_FUNC(findLocalPointAndOrientation, l_SubmodelInstance, "vector, orientation, [boolean world = true]", "Calculates the coordinates and orientation in the submodel's frame of reference, of a point and orientation in world coordinates [world = true] / in the object's frame of reference [world = false]", "vector, orientation", "Vector and orientation, or empty values if a handle is invalid")
{
	vec3d local_pnt;
	matrix local_orient;

	submodelinstance_h* smih = nullptr;
	vec3d global_pnt = vmd_zero_vector;
	matrix_h* global_orient = nullptr;
	bool fromWorld = true;

	if (!ade_get_args(L, "ooo|b", l_SubmodelInstance.GetPtr(&smih), l_Vector.Get(&global_pnt), l_Matrix.GetPtr(&global_orient), &fromWorld))
		return ade_set_error(L, "oo", l_Vector.Set(vmd_zero_vector), l_Matrix.Set(matrix_h(&vmd_zero_matrix)));

	if (!smih->isValid())
		return ade_set_error(L, "oo", l_Vector.Set(vmd_zero_vector), l_Matrix.Set(matrix_h(&vmd_zero_matrix)));

	auto pmi = smih->GetModelInstance();
	if (fromWorld && pmi->objnum < 0)
		return ade_set_error(L, "oo", l_Vector.Set(vmd_zero_vector), l_Matrix.Set(matrix_h(&vmd_zero_matrix)));

	model_instance_global_to_local_point_orient(&local_pnt, &local_orient, &global_pnt, global_orient->GetMatrix(), smih->GetModel(), pmi, smih->GetSubmodelIndex(), fromWorld ? &Objects[pmi->objnum].orient : nullptr, fromWorld ? &Objects[pmi->objnum].pos : nullptr);
	
	return ade_set_args(L, "oo", l_Vector.Set(local_pnt), l_Matrix.Set(matrix_h(&local_orient)));
}


ADE_OBJ(l_ModelSubmodelInstances, modelsubmodelinstances_h, "submodel_instances", "Array of submodel instances");

modelsubmodelinstances_h::modelsubmodelinstances_h(polymodel_instance *pmi) : modelinstance_h(pmi){}
modelsubmodelinstances_h::modelsubmodelinstances_h() : modelinstance_h(){}

ADE_FUNC(__len, l_ModelSubmodelInstances, nullptr, "Number of submodel instances on model", "number", "Number of model submodel instances")
{
	modelsubmodelinstances_h *msih = nullptr;
	if (!ade_get_args(L, "o", l_ModelSubmodelInstances.GetPtr(&msih)))
		return ade_set_error(L, "i", 0);

	if (!msih->isValid())
		return ade_set_error(L, "i", 0);

	auto pmi = msih->Get();
	if (!pmi)
		return ade_set_error(L, "i", 0);
	auto pm = model_get(pmi->model_num);
	if (!pm)
		return ade_set_error(L, "i", 0);

	return ade_set_args(L, "i", pm->n_models);
}

ADE_INDEXER(l_ModelSubmodelInstances, "submodel_instance", "number|string IndexOrName", "submodel_instance", "Model submodel instances, or invalid modelsubmodelinstances handle if model instance handle is invalid")
{
	modelsubmodelinstances_h *msih = nullptr;
	int index = -1;

	if (lua_isnumber(L, 2))
	{
		if (!ade_get_args(L, "oi", l_ModelSubmodelInstances.GetPtr(&msih), &index))
			return ade_set_error(L, "o", l_SubmodelInstance.Set(submodelinstance_h()));

		if (!msih->isValid())
			return ade_set_error(L, "o", l_SubmodelInstance.Set(submodelinstance_h()));

		index--; // Lua --> C/C++
	}
	else if (lua_isstring(L, 2))
	{
		const char *name = nullptr;

		if (!ade_get_args(L, "os", l_ModelSubmodelInstances.GetPtr(&msih), &name))
			return ade_set_error(L, "o", l_SubmodelInstance.Set(submodelinstance_h()));

		if (!msih->isValid() || name == nullptr)
			return ade_set_error(L, "o", l_SubmodelInstance.Set(submodelinstance_h()));

		index = model_find_submodel_index(msih->Get()->model_num, name);
	}
	else
	{
		submodel_h *smh = nullptr;

		if (!ade_get_args(L, "oo", l_ModelSubmodelInstances.GetPtr(&msih), l_Submodel.GetPtr(&smh)))
			return ade_set_error(L, "o", l_SubmodelInstance.Set(submodelinstance_h()));

		if (!msih->isValid() || !smh->isValid())
			return ade_set_error(L, "o", l_SubmodelInstance.Set(submodelinstance_h()));

		index = smh->GetSubmodelIndex();
	}

	auto pmi = msih->Get();
	auto pm = model_get(pmi->model_num);

	if (index < 0 || index >= pm->n_models)
		return ade_set_error(L, "o", l_SubmodelInstance.Set(submodelinstance_h()));

	return ade_set_args(L, "o", l_SubmodelInstance.Set(submodelinstance_h(pmi, index)));
}

}
}
