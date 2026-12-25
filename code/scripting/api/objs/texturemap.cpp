//
//

#include "texturemap.h"
#include "texture.h"

#include "bmpman/bmpman.h"
#include "math/curve.h"
#include "model/modelmaterial.h"
#include "starfield/starfield.h"

namespace scripting::api
{

int model_find_texture_slot(const polymodel *pm, const char *name)
{
	if (pm == nullptr || name == nullptr)
		return -1;

	for (int i = 0; i < pm->n_textures; i++)
	{
		int tnum = pm->maps[i].FindTexture(name);
		if (tnum >= 0)
			return i * TM_NUM_TYPES + tnum;
	}

	for (int i = 0; i < pm->n_textures; i++)
	{
		int tnum = pm->maps[i].FindOriginalTexture(name);
		if (tnum >= 0)
			return i * TM_NUM_TYPES + tnum;
	}

	return -1;
}

int model_instance_find_texture_slot(const polymodel_instance *pmi, const polymodel *pm, const char *name)
{
	if (pmi == nullptr || name == nullptr)
		return -1;

	if (pmi->texture_replace != nullptr)
	{
		char fname[MAX_FILENAME_LEN];

		for (int i = 0; i < MAX_REPLACEMENT_TEXTURES; i++)
		{
			int handle = (*pmi->texture_replace)[i];
			if (handle < 0)
				continue;

			bm_get_filename(handle, fname);
			if (!strextcmp(fname, name))
				return i;
		}
	}

	return model_find_texture_slot(pm, name);
}


int model_slot_texture(const texture_map &tmap, int slot)
{
	int texture = tmap.textures[slot].GetTexture();

	if (slot == TM_BASE_TYPE && texture < 0)
		return REPLACE_WITH_INVISIBLE;

	return texture;
}

void model_textures_changed(int model_num, int pmi_id)
{
	if (Nmodel_instance_num < 0)
		return;

	// the skybox can share its replacement textures with the instance that changed
	const auto skybox = model_get_instance(Nmodel_instance_num);
	bool affected = (pmi_id < 0) ? skybox->model_num == model_num : pmi_id == Nmodel_instance_num;
	if (pmi_id >= 0 && skybox->texture_replace != nullptr && skybox->texture_replace == model_get_instance(pmi_id)->texture_replace)
		affected = true;

	if (affected)
		stars_invalidate_environment_map();
}


texture_map_h::texture_map_h()
	: model_num(-1), pmi_id(-1), owner_sig(-1), map_index(-1)
{}
texture_map_h::texture_map_h(polymodel *pm, int n_map_index)
	: model_num(pm ? pm->id : -1), pmi_id(-1), owner_sig(-1), map_index(n_map_index)
{}
texture_map_h::texture_map_h(polymodel_instance *pmi, int n_map_index)
	: model_num(pmi ? pmi->model_num : -1), pmi_id(pmi ? pmi->id : -1), owner_sig(model_instance_owner_signature(pmi ? pmi->id : -1)), map_index(n_map_index)
{}

polymodel *texture_map_h::GetModel() const
{
	return isValid() ? model_get(model_num) : nullptr;
}
polymodel_instance *texture_map_h::GetModelInstance() const
{
	return (isValid() && pmi_id >= 0) ? model_get_instance(pmi_id) : nullptr;
}
texture_map *texture_map_h::Get() const
{
	return isValid() ? &model_get(model_num)->maps[map_index] : nullptr;
}

int texture_map_h::GetModelID() const
{
	return isValid() ? model_num : -1;
}
int texture_map_h::GetModelInstanceID() const
{
	return isValid() ? pmi_id : -1;
}
int texture_map_h::GetIndex() const
{
	return isValid() ? map_index : -1;
}

bool texture_map_h::isInstance() const
{
	return pmi_id >= 0;
}

int texture_map_h::GetSlotTexture(int slot) const
{
	if (!isValid() || slot < 0 || slot >= TM_NUM_TYPES)
		return -1;

	if (pmi_id >= 0)
	{
		auto pmi = model_get_instance(pmi_id);
		if (pmi->texture_replace != nullptr)
		{
			int replacement = (*pmi->texture_replace)[map_index * TM_NUM_TYPES + slot];
			if (replacement >= 0 || replacement == REPLACE_WITH_INVISIBLE)
				return replacement;
		}
	}

	return model_slot_texture(model_get(model_num)->maps[map_index], slot);
}

void texture_map_h::SetSlotTexture(int slot, int bm_handle) const
{
	if (!isValid() || slot < 0 || slot >= TM_NUM_TYPES)
		return;

	if (pmi_id >= 0)
	{
		// an invalid handle clears the replacement
		modelinstance_set_slot_texture(model_get_instance(pmi_id), map_index, slot, bm_handle);
	}
	else
	{
		// an invalid handle blanks the slot
		model_get(model_num)->maps[map_index].textures[slot].SetTexture(bm_is_valid(bm_handle) ? bm_handle : -1, true);
	}

	model_textures_changed(model_num, pmi_id);
}

bool texture_map_h::isValid() const
{
	if (model_num < 0 || map_index < 0)
		return false;

	if (pmi_id >= 0)
	{
		if (!model_instance_exists(pmi_id) || model_get_instance(pmi_id)->model_num != model_num)
			return false;

		// the instance number may have been reused by another object
		if (model_instance_owner_signature(pmi_id) != owner_sig)
			return false;
	}

	auto pm = model_get(model_num);
	return pm != nullptr && map_index < pm->n_textures;
}


//**********HANDLE: texture_map
ADE_OBJ(l_TextureMap, texture_map_h, "texture_map", "One material of a model: the set of " SCP_TOKEN_TO_STR(TM_NUM_TYPES) " texture slots (base, glow, specular, normal, height, misc, reflectance, ambient occlusion) that the model draws a group of polygons with.  Handles come from the TextureMaps array of a model or of a model instance (ship, prop, etc.).  A model-level handle reads and writes the shared model, and so affects everything drawn with that model, except where an instance has its own replacement for the slot; such a change lasts until it is reset (see resetToOriginal()) or the mission ends.  At either level, a material whose base map is blank is not drawn at all, which is how a model marks an invisible material such as a force field; such a base map reads back as the invisible texture.  (Thruster and warp effect materials also have no base map, since other code draws them, so they read back as invisible too.)  An instance-level handle reads the instance's replacement texture for a slot if one is set (otherwise the model's texture; an invisible slot reads back as the invisible texture) and writes replacement textures on that instance only.  The flat \"textures\" and \"modelinstancetextures\" handles expose the same slots as one array with " SCP_TOKEN_TO_STR(TM_NUM_TYPES) " entries per material.");

// Setter documentation shared by every slot accessor
#define TEXTURE_MAP_SET_DOC "At instance level, a new texture changes only this slot, and the slot keeps its pattern and glow settings.  At instance level, assign nil or an invalid texture handle to clear the replacement, or the invisible texture (see gr.loadTexture) to make the slot draw nothing.  At model level, nil, an invalid handle, and the invisible texture all blank the slot; blanking the base map makes the whole material invisible."

// Gets or sets one slot of a texture map; the caller has already parsed the arguments, and value_index is the stack
// position of the value being assigned
static int texture_map_slot(lua_State *L, texture_map_h *tmh, int slot, texture_h *new_tex, int value_index)
{
	if (tmh == nullptr || !tmh->isValid())
		return ade_set_error(L, "o", l_Texture.Set(texture_h()));

	if (ADE_SETTING_VAR)
	{
		if (new_tex != nullptr)
			tmh->SetSlotTexture(slot, new_tex->handle);
		else if (lua_isnil(L, value_index))
			tmh->SetSlotTexture(slot, -1);
	}

	return ade_set_args(L, "o", l_Texture.Set(texture_h(tmh->GetSlotTexture(slot))));
}

// Parses the arguments of a slot virtvar and gets or sets that slot
static int texture_map_slot_virtvar(lua_State *L, int slot)
{
	texture_map_h *tmh = nullptr;
	texture_h *new_tex = nullptr;
	if (!ade_get_args(L, "o|o", l_TextureMap.GetPtr(&tmh), l_Texture.GetPtr(&new_tex)))
		return ade_set_error(L, "o", l_Texture.Set(texture_h()));

	return texture_map_slot(L, tmh, slot, new_tex, 2);
}

ADE_VIRTVAR(BaseMap, l_TextureMap, "texture", "Base (diffuse) texture.  " TEXTURE_MAP_SET_DOC, "texture", "Base texture, or invalid texture handle if the handle is invalid")
{
	return texture_map_slot_virtvar(L, TM_BASE_TYPE);
}

ADE_VIRTVAR(GlowMap, l_TextureMap, "texture", "Glow texture (-glow).  " TEXTURE_MAP_SET_DOC, "texture", "Glow texture, or invalid texture handle if the handle is invalid")
{
	return texture_map_slot_virtvar(L, TM_GLOW_TYPE);
}

ADE_VIRTVAR(SpecularMap, l_TextureMap, "texture", "Specular texture (-shine).  " TEXTURE_MAP_SET_DOC, "texture", "Specular texture, or invalid texture handle if the handle is invalid")
{
	return texture_map_slot_virtvar(L, TM_SPECULAR_TYPE);
}

ADE_VIRTVAR(NormalMap, l_TextureMap, "texture", "Normal texture (-normal).  " TEXTURE_MAP_SET_DOC, "texture", "Normal texture, or invalid texture handle if the handle is invalid")
{
	return texture_map_slot_virtvar(L, TM_NORMAL_TYPE);
}

ADE_VIRTVAR(HeightMap, l_TextureMap, "texture", "Height texture (-height).  " TEXTURE_MAP_SET_DOC, "texture", "Height texture, or invalid texture handle if the handle is invalid")
{
	return texture_map_slot_virtvar(L, TM_HEIGHT_TYPE);
}

ADE_VIRTVAR(MiscMap, l_TextureMap, "texture", "Misc (utility) texture (-misc).  " TEXTURE_MAP_SET_DOC, "texture", "Misc texture, or invalid texture handle if the handle is invalid")
{
	return texture_map_slot_virtvar(L, TM_MISC_TYPE);
}

ADE_VIRTVAR(ReflectanceMap, l_TextureMap, "texture", "Reflectance texture (-reflect), holding specular and gloss.  " TEXTURE_MAP_SET_DOC, "texture", "Reflectance texture, or invalid texture handle if the handle is invalid")
{
	return texture_map_slot_virtvar(L, TM_SPEC_GLOSS_TYPE);
}

ADE_VIRTVAR(AmbientOcclusionMap, l_TextureMap, "texture", "Ambient occlusion texture (-ao).  " TEXTURE_MAP_SET_DOC, "texture", "Ambient occlusion texture, or invalid texture handle if the handle is invalid")
{
	return texture_map_slot_virtvar(L, TM_AMBIENT_TYPE);
}

ADE_INDEXER(l_TextureMap, "number Slot", "Gets or sets a texture slot by 1-based slot number, in the order base, glow, specular, normal, height, misc, reflectance, ambient occlusion (the same order the flat \"textures\" handle uses within each material).  " TEXTURE_MAP_SET_DOC, "texture", "Texture, or invalid texture handle if the handle or the slot number is invalid")
{
	texture_map_h *tmh = nullptr;
	int slot = -1;
	texture_h *new_tex = nullptr;
	if (!ade_get_args(L, "oi|o", l_TextureMap.GetPtr(&tmh), &slot, l_Texture.GetPtr(&new_tex)))
		return ade_set_error(L, "o", l_Texture.Set(texture_h()));

	if (slot < 1 || slot > TM_NUM_TYPES)
		return ade_set_error(L, "o", l_Texture.Set(texture_h()));

	return texture_map_slot(L, tmh, slot - 1, new_tex, 3);
}

ADE_FUNC(__len, l_TextureMap, nullptr, "Number of texture slots in a material, i.e. " SCP_TOKEN_TO_STR(TM_NUM_TYPES), "number", "Number of slots, or 0 if handle is invalid")
{
	texture_map_h *tmh = nullptr;
	if (!ade_get_args(L, "o", l_TextureMap.GetPtr(&tmh)))
		return ade_set_error(L, "i", 0);

	if (!tmh->isValid())
		return ade_set_error(L, "i", 0);

	return ade_set_args(L, "i", TM_NUM_TYPES);
}

ADE_FUNC(__eq, l_TextureMap, "texture_map, texture_map", "Checks if two handles refer to the same material of the same model or model instance", "boolean", "True if the handles are equal")
{
	texture_map_h *tmh1;
	texture_map_h *tmh2;

	if (!ade_get_args(L, "oo", l_TextureMap.GetPtr(&tmh1), l_TextureMap.GetPtr(&tmh2)))
		return ADE_RETURN_NIL;

	if (tmh1->GetModelID() == tmh2->GetModelID() && tmh1->GetModelInstanceID() == tmh2->GetModelInstanceID() && tmh1->GetIndex() == tmh2->GetIndex())
		return ADE_RETURN_TRUE;

	return ADE_RETURN_FALSE;
}

ADE_VIRTVAR(Index, l_TextureMap, nullptr, "1-based index of this material in the TextureMaps array.  The material's first entry in the flat \"textures\" array is at (Index-1)*" SCP_TOKEN_TO_STR(TM_NUM_TYPES) "+1.", "number", "Index, or 0 if handle is invalid")
{
	texture_map_h *tmh = nullptr;
	if (!ade_get_args(L, "o", l_TextureMap.GetPtr(&tmh)))
		return ade_set_error(L, "i", 0);

	if (!tmh->isValid())
		return ade_set_error(L, "i", 0);

	if (ADE_SETTING_VAR)
		LuaError(L, "This property is read only.");

	return ade_set_args(L, "i", tmh->GetIndex() + 1);
}

ADE_VIRTVAR(Name, l_TextureMap, nullptr, "Name of this material in the model file, in lowercase.  It does not change if a replacement is active.  More than one material of a model can have the same name.", "string", "Name, or empty string if handle is invalid")
{
	texture_map_h *tmh = nullptr;
	if (!ade_get_args(L, "o", l_TextureMap.GetPtr(&tmh)))
		return ade_set_error(L, "s", "");

	texture_map *tmap = tmh->Get();
	if (tmap == nullptr)
		return ade_set_error(L, "s", "");

	if (ADE_SETTING_VAR)
		LuaError(L, "This property is read only.");

	return ade_set_args(L, "s", tmap->name.c_str());
}

ADE_VIRTVAR(IsTransparent, l_TextureMap, nullptr, "Whether the model marks this material as transparent (-trans)", "boolean", "true if transparent, false if not or if handle is invalid")
{
	texture_map_h *tmh = nullptr;
	if (!ade_get_args(L, "o", l_TextureMap.GetPtr(&tmh)))
		return ade_set_error(L, "b", false);

	texture_map *tmap = tmh->Get();
	if (tmap == nullptr)
		return ade_set_error(L, "b", false);

	if (ADE_SETTING_VAR)
		LuaError(L, "This property is read only.");

	return ade_set_args(L, "b", tmap->is_transparent);
}

ADE_VIRTVAR(IsAmbient, l_TextureMap, nullptr, "Whether the model marks this material as ambient (-amb in its texture filename).  The renderer does not currently use this.", "boolean", "true if ambient, false if not or if handle is invalid")
{
	texture_map_h *tmh = nullptr;
	if (!ade_get_args(L, "o", l_TextureMap.GetPtr(&tmh)))
		return ade_set_error(L, "b", false);

	texture_map *tmap = tmh->Get();
	if (tmap == nullptr)
		return ade_set_error(L, "b", false);

	if (ADE_SETTING_VAR)
		LuaError(L, "This property is read only.");

	return ade_set_args(L, "b", tmap->is_ambient);
}

ADE_FUNC(resetToOriginal, l_TextureMap, nullptr, "Model-level handles only: restores every slot of this material to the texture loaded from the model file.  This also happens automatically when the mission ends.", "boolean", "true if reset, false if the handle is invalid or is an instance-level handle")
{
	texture_map_h *tmh = nullptr;
	if (!ade_get_args(L, "o", l_TextureMap.GetPtr(&tmh)))
		return ADE_RETURN_NIL;

	texture_map *tmap = tmh->Get();
	if (tmap == nullptr || tmh->isInstance())
		return ADE_RETURN_FALSE;

	tmap->ResetToOriginal();
	model_textures_changed(tmh->GetModelID(), -1);

	return ADE_RETURN_TRUE;
}

ADE_FUNC(resetToModel, l_TextureMap, nullptr, "Instance-level handles only: clears the " SCP_TOKEN_TO_STR(TM_NUM_TYPES) " replacement textures of this material, and the settings and animations that came with them, so that the instance draws the model's textures again.  This clears replacements from every source, including the ship class table, the mission, and scripts.  Instances that share this instance's replacement textures are affected too: those assigned each other's Textures or TextureMaps, and debris from a ship's hull.", "boolean", "true if cleared, false if the handle is invalid or is a model-level handle")
{
	texture_map_h *tmh = nullptr;
	if (!ade_get_args(L, "o", l_TextureMap.GetPtr(&tmh)))
		return ADE_RETURN_NIL;

	polymodel_instance *pmi = tmh->GetModelInstance();
	if (pmi == nullptr)
		return ADE_RETURN_FALSE;

	if (pmi->texture_replace != nullptr)
	{
		texture_material_clear_replacement(*pmi->texture_replace, tmh->GetIndex());
		model_textures_changed(pmi->model_num, pmi->id);
	}

	return ADE_RETURN_TRUE;
}

#define TEXTURE_MAP_SHARED_DOC "  Instances that share this instance's replacement textures change too."
#define TEXTURE_MAP_SLOT_DOC "  Slot is a slot number (see the indexer) or a slot name of a .mat file: Diffuse, Glow, Specular, Normal, Height, Misc, Reflect, or AO."
#define TEXTURE_MAP_CHANGE_RETURN_DOC "true if the material changed, false otherwise, or if the handle is invalid or is a model-level handle.  The log has the reason."

// Gets the slot from the second argument, which is a 1-based slot number or a slot name.  Returns -1 if there is no such slot.
static int get_slot_argument(lua_State *L)
{
	if (lua_isnumber(L, 2))
	{
		const auto number = lua_tonumber(L, 2);
		return (number >= 1 && number <= TM_NUM_TYPES) ? static_cast<int>(number) - 1 : -1;
	}
	if (lua_isstring(L, 2))
		return texture_material_slot_lookup(lua_tostring(L, 2));

	return -1;
}

// Applies a change to one material of a model instance, and pushes the boolean return value
static int change_texture_map(lua_State *L, const texture_map_h *tmh, const texture_material_change &change)
{
	auto pmi = tmh->GetModelInstance();
	if (pmi == nullptr)
		return ADE_RETURN_FALSE;

	SCP_string error;
	if (!modelinstance_change_texture_map(pmi, tmh->GetIndex(), change, error))
	{
		mprintf(("Cannot change the material '%s'. %s\n", tmh->Get()->name.c_str(), error.c_str()));
		return ADE_RETURN_FALSE;
	}

	model_textures_changed(pmi->model_num, pmi->id);
	return ADE_RETURN_TRUE;
}

ADE_FUNC(applyMaterial, l_TextureMap, "string Name", "Instance-level handles only: replaces the full look of this material.  Name is a material from a .mat file, an image, or \"invisible\".  A material from a .mat file replaces all slots, and its animation starts immediately, except the patterns and curves that have +Autostart: no.  An image replaces the base map and clears the changes that an earlier material, setColor(), setPattern(), setCurve(), or setGlow() made in the other slots.  To change only the base map, use BaseMap." TEXTURE_MAP_SHARED_DOC, "boolean", "true if the material was applied, false if the engine cannot find Name, or if the handle is invalid or is a model-level handle")
{
	texture_map_h *tmh = nullptr;
	const char *name = nullptr;
	if (!ade_get_args(L, "os", l_TextureMap.GetPtr(&tmh), &name))
		return ADE_RETURN_FALSE;

	auto pmi = tmh->GetModelInstance();
	if (pmi == nullptr || !modelinstance_apply_material(pmi, tmh->GetIndex(), name))
		return ADE_RETURN_FALSE;

	model_textures_changed(pmi->model_num, pmi->id);
	return ADE_RETURN_TRUE;
}

ADE_FUNC(setColor, l_TextureMap, "number/string Slot, number Red, number Green, number Blue, [number Alpha]", "Instance-level handles only: changes one slot to a single color." TEXTURE_MAP_SLOT_DOC "  Normal and Misc cannot have a color.  All values are in the range 0 to 1.  Alpha is the opacity for Diffuse (default 1) or the gloss for Reflect (default 0.6).  The other slots ignore it." TEXTURE_MAP_SHARED_DOC, "boolean", TEXTURE_MAP_CHANGE_RETURN_DOC)
{
	texture_map_h *tmh = nullptr;
	vec3d color = vmd_zero_vector;
	float alpha = -1.0f;
	if (!ade_get_args(L, "o*fff|f", l_TextureMap.GetPtr(&tmh), &color.xyz.x, &color.xyz.y, &color.xyz.z, &alpha))
		return ADE_RETURN_FALSE;

	texture_material_change change;
	change.kind = texture_material_change::Kind::Color;
	change.slot = get_slot_argument(L);
	change.value.color = color;
	if (alpha >= 0.0f)
		change.value.alpha = change.value.gloss = alpha;

	return change_texture_map(L, tmh, change);
}

ADE_FUNC(setPattern, l_TextureMap, "number/string Slot, string Pattern, [number FPS = 60, boolean Loop = true, boolean Autostart = true]", "Instance-level handles only: changes the scalar pattern of one slot, as the +Scalar, +FPS, +Loop, and +Autostart lines of a .mat file do.  The slot keeps its texture.  The pattern replaces a curve.  An empty pattern removes the pattern or the curve." TEXTURE_MAP_SLOT_DOC TEXTURE_MAP_SHARED_DOC, "boolean", TEXTURE_MAP_CHANGE_RETURN_DOC)
{
	texture_map_h *tmh = nullptr;
	const char *pattern = nullptr;
	texture_material_change change;
	auto &scalar = change.value.scalar;
	if (!ade_get_args(L, "o*s|fbb", l_TextureMap.GetPtr(&tmh), &pattern, &scalar.fps, &scalar.loop, &scalar.autostart))
		return ADE_RETURN_FALSE;

	change.kind = texture_material_change::Kind::Scalar;
	change.slot = get_slot_argument(L);
	scalar.pattern = pattern;
	SCP_tolower(scalar.pattern);

	return change_texture_map(L, tmh, change);
}

ADE_FUNC(setCurve, l_TextureMap, "number/string Slot, string Curve, [number Duration = 1, boolean Loop = true, boolean Autostart = true]", "Instance-level handles only: changes the strength of one slot with a curve from curves.tbl, as the +Curve, +Duration, +Loop, and +Autostart lines of a .mat file do.  Duration is the time in seconds from x = 0 to the last keyframe.  The slot keeps its texture.  The curve replaces a pattern.  An empty name removes the curve or the pattern." TEXTURE_MAP_SLOT_DOC TEXTURE_MAP_SHARED_DOC, "boolean", TEXTURE_MAP_CHANGE_RETURN_DOC)
{
	texture_map_h *tmh = nullptr;
	const char *name = nullptr;
	texture_material_change change;
	auto &scalar = change.value.scalar;
	if (!ade_get_args(L, "o*s|fbb", l_TextureMap.GetPtr(&tmh), &name, &scalar.duration, &scalar.loop, &scalar.autostart))
		return ADE_RETURN_FALSE;

	change.kind = texture_material_change::Kind::Scalar;
	change.slot = get_slot_argument(L);
	if (*name != '\0')
	{
		// a scalar without a curve removes the animation, so an unknown name must stop here
		scalar.curve = curve_get_by_name(name);
		if (!scalar.IsCurve())
		{
			mprintf(("Cannot change the slot of a material. The curve '%s' does not exist.\n", name));
			return ADE_RETURN_FALSE;
		}
	}

	return change_texture_map(L, tmh, change);
}

ADE_FUNC(setGlow, l_TextureMap, "number Intensity, [number SrgbMultiplier = 3]", "Instance-level handles only: changes the brightness of the glow map, as the +Intensity and +SrgbMultiplier lines of a .mat file do." TEXTURE_MAP_SHARED_DOC, "boolean", TEXTURE_MAP_CHANGE_RETURN_DOC)
{
	texture_map_h *tmh = nullptr;
	texture_material_change change;
	auto &glow = change.value.glow;
	if (!ade_get_args(L, "of|f", l_TextureMap.GetPtr(&tmh), &glow.intensity, &glow.srgb_multiplier))
		return ADE_RETURN_FALSE;

	change.kind = texture_material_change::Kind::Glow;
	change.slot = TM_GLOW_TYPE;

	return change_texture_map(L, tmh, change);
}

ADE_FUNC(triggerAnimation, l_TextureMap, nullptr, "Instance-level handles only: starts the material animation from the beginning.  The +Scalar or +Curve lines of a .mat file, setPattern(), or setCurve() define this animation.  This also starts the patterns and curves that do not start automatically.  The frames of animated image files do not change." TEXTURE_MAP_SHARED_DOC, "boolean", "true if the animation started, false if the handle is invalid or is a model-level handle")
{
	texture_map_h *tmh = nullptr;
	if (!ade_get_args(L, "o", l_TextureMap.GetPtr(&tmh)))
		return ADE_RETURN_FALSE;

	auto pmi = tmh->GetModelInstance();
	if (pmi == nullptr)
		return ADE_RETURN_FALSE;

	texture_material_trigger_animation(modelinstance_get_replacements(pmi), tmh->GetIndex());
	return ADE_RETURN_TRUE;
}


//**********HANDLE: texturemaps
ADE_OBJ(l_ModelTextureMaps, model_h, "texturemaps", "Array of a model's materials, as model-level texture_map handles.  Entry N corresponds to entries (N-1)*" SCP_TOKEN_TO_STR(TM_NUM_TYPES) "+1 through N*" SCP_TOKEN_TO_STR(TM_NUM_TYPES) " of the model's flat \"textures\" handle.");

ADE_FUNC(__len, l_ModelTextureMaps, nullptr, "Number of materials on the model", "number", "Number of materials, or 0 if handle is invalid")
{
	model_h *mdl = nullptr;
	if (!ade_get_args(L, "o", l_ModelTextureMaps.GetPtr(&mdl)))
		return ade_set_error(L, "i", 0);

	polymodel *pm = mdl->Get();
	if (pm == nullptr)
		return ade_set_error(L, "i", 0);

	return ade_set_args(L, "i", pm->n_textures);
}

ADE_INDEXER(l_ModelTextureMaps, "number/string IndexOrTextureFilename", "Gets a material by 1-based index, or by the filename of the texture in any of its slots.  If several materials use the file, the first one is returned.  If no material's current textures match, the textures loaded from the model file are checked the same way.", "texture_map", "Material handle, or invalid texture_map handle if the model handle is invalid or nothing matches")
{
	model_h *mdl = nullptr;
	int index = -1;

	if (lua_isnumber(L, 2))
	{
		if (!ade_get_args(L, "oi", l_ModelTextureMaps.GetPtr(&mdl), &index))
			return ade_set_error(L, "o", l_TextureMap.Set(texture_map_h()));

		index--;	// Lua -> FS2
	}
	else
	{
		const char *name = nullptr;
		if (!ade_get_args(L, "os", l_ModelTextureMaps.GetPtr(&mdl), &name))
			return ade_set_error(L, "o", l_TextureMap.Set(texture_map_h()));

		int slot = model_find_texture_slot(mdl->Get(), name);
		if (slot < 0)
			return ade_set_error(L, "o", l_TextureMap.Set(texture_map_h()));

		index = slot / TM_NUM_TYPES;
	}

	polymodel *pm = mdl->Get();
	if (pm == nullptr || index < 0 || index >= pm->n_textures)
		return ade_set_error(L, "o", l_TextureMap.Set(texture_map_h()));

	if (ADE_SETTING_VAR)
		LuaError(L, "Assigning texture maps is not supported");

	return ade_set_args(L, "o", l_TextureMap.Set(texture_map_h(pm, index)));
}


//**********HANDLE: modelinstancetexturemaps
ADE_OBJ(l_ModelInstanceTextureMaps, modelinstance_h, "modelinstancetexturemaps", "Array of a model instance's materials, as instance-level texture_map handles.  It has the same layout as the model's \"texturemaps\" array; see also the flat \"modelinstancetextures\" handle.");

ADE_FUNC(__len, l_ModelInstanceTextureMaps, nullptr, "Number of materials on the model instance", "number", "Number of materials, or 0 if handle is invalid")
{
	modelinstance_h *mih = nullptr;
	if (!ade_get_args(L, "o", l_ModelInstanceTextureMaps.GetPtr(&mih)))
		return ade_set_error(L, "i", 0);

	polymodel *pm = mih->GetModel();
	if (pm == nullptr)
		return ade_set_error(L, "i", 0);

	return ade_set_args(L, "i", pm->n_textures);
}

ADE_INDEXER(l_ModelInstanceTextureMaps, "number/string IndexOrTextureFilename", "Gets a material by 1-based index, or by texture filename.  A filename is matched first against this instance's replacement textures, then against the texture in any slot of any material of the model, and then against the textures loaded from the model file; if several materials match, the first one is returned.", "texture_map", "Material handle, or invalid texture_map handle if the model instance handle is invalid or nothing matches")
{
	modelinstance_h *mih = nullptr;
	int index = -1;

	if (lua_isnumber(L, 2))
	{
		if (!ade_get_args(L, "oi", l_ModelInstanceTextureMaps.GetPtr(&mih), &index))
			return ade_set_error(L, "o", l_TextureMap.Set(texture_map_h()));

		index--;	// Lua -> FS2
	}
	else
	{
		const char *name = nullptr;
		if (!ade_get_args(L, "os", l_ModelInstanceTextureMaps.GetPtr(&mih), &name))
			return ade_set_error(L, "o", l_TextureMap.Set(texture_map_h()));

		int slot = model_instance_find_texture_slot(mih->Get(), mih->GetModel(), name);
		if (slot < 0)
			return ade_set_error(L, "o", l_TextureMap.Set(texture_map_h()));

		index = slot / TM_NUM_TYPES;
	}

	polymodel_instance *pmi = mih->Get();
	polymodel *pm = mih->GetModel();
	if (pmi == nullptr || pm == nullptr || index < 0 || index >= pm->n_textures)
		return ade_set_error(L, "o", l_TextureMap.Set(texture_map_h()));

	if (ADE_SETTING_VAR)
		LuaError(L, "Assigning texture maps is not supported");

	return ade_set_args(L, "o", l_TextureMap.Set(texture_map_h(pmi, index)));
}

}
