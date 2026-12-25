#pragma once

#include "globalincs/pstypes.h"
#include "model/model.h"

// The definition of one texture slot. A slot holds a file name, a single color, or nothing.
struct texture_material_slot {
	SCP_string file;               // file name without extension; empty if the slot has no file
	bool has_color = false;        // true if the slot is a single color
	vec3d color = vmd_zero_vector; // red, green and blue in the range 0 to 1
	float alpha = 1.0f;            // opacity of a color in the diffuse slot, 0 to 1
	float gloss = 0.6f;            // gloss of a color in the reflectance slot, 0 to 1; the default of the model shader
	texture_scalar scalar;         // optional change over time, from a pattern or from a curve of curves.tbl
	texture_glow_params glow;      // only the glow slot uses it

	bool empty() const { return file.empty() && !has_color; }

	// the alpha of the color bitmap; the shader reads the gloss from the alpha of a reflectance map, and it uses the
	// alpha of the other maps only for the diffuse map
	float ColorAlpha(int type) const
	{
		if (type == TM_SPEC_GLOSS_TYPE)
			return gloss;
		return type == TM_BASE_TYPE ? alpha : 1.0f;
	}
};

// Return true if a slot can hold a single color. The shader does not read normal maps and utility maps as colors.
inline bool texture_material_slot_allows_color(int type)
{
	return type != TM_NORMAL_TYPE && type != TM_MISC_TYPE;
}

// Return true if the engine uses the maps of this slot. The command line and the graphics code can turn off glow,
// specular, reflectance, normal and height maps. FRED uses all maps.
bool texture_material_slot_enabled(int type);

// A texture material definition, read from a .mat file in the maps directory.
// The name of the .mat file (without extension) is the texture name that a model refers to.
// The engine ignores a .mat file if a different mod with a higher priority has an image with the same name.
// The definition holds only file names. The engine loads the images when a model uses them.
struct texture_material_def {
	SCP_string name;                  // lowercase name of the material, without extension
	bool pseudo = false;              // true if the engine built it from the image files, not from a .mat file
	texture_material_slot maps[TM_NUM_TYPES];
};

// A change of one property of the material of one model instance. It does not change the .mat file or any other object.
struct texture_material_change {
	enum class Kind {
		Map,    // use the image value.file; an empty name removes the map
		Color,  // use value.color, with value.alpha in the diffuse slot or value.gloss in the reflectance slot
		Scalar, // use value.scalar; an inactive scalar removes the pattern or the curve
		Glow    // use value.glow; the slot is always the glow slot
	};

	SCP_string texture;             // name of the texture in the model
	Kind kind = Kind::Map;
	int slot = TM_BASE_TYPE;
	texture_material_slot value;

	// For a ship that is not in the mission yet: the number of texture replacements that the ship had before this
	// change. It keeps the order of the replacements and the changes.
	size_t num_replacements = 0;
};

// Return true if a scalar pattern has one or more letters, and all of them are in the range a to z (lowercase).
bool texture_material_pattern_is_valid(const SCP_string& pattern);

// Load the image files of a material before it is applied, so that the application does not read the disk. The caller
// must release each handle with bm_release_ref.
SCP_vector<int> texture_material_load_files(const texture_material_def& def);

// Get the slot (a TM_* value) from the name that a .mat file uses, without "$" and ":". Returns -1 for an unknown name.
int texture_material_slot_lookup(const char* name);

// Get the names of all slots, in the order of the documentation.
SCP_vector<SCP_string> texture_material_slot_names();

// Return true if a change has valid values. If not, error gets the reason.
bool texture_material_change_is_valid(const texture_material_change& change, SCP_string& error);

// Change the material that a model instance shows. The first change of a slot copies the map and the settings of the model
// to the replacement table of the instance, and then only the copy changes. A new pattern starts immediately, if it has
// autostart. Returns false if the instance did not change, and error gets the reason.
bool modelinstance_change_material(polymodel_instance* pmi, const texture_material_change& change, SCP_string& error);

// Like modelinstance_change_material, but for one texture of the model. tmap_index is the index into polymodel::maps, and
// the name in the change has no effect. The change also affects the instances that share the replacement table.
bool modelinstance_change_texture_map(polymodel_instance* pmi, int tmap_index, const texture_material_change& change, SCP_string& error);

// Put a texture into one slot of a model instance. The other slots do not change, and the slot keeps its pattern and its
// glow settings. An invalid handle clears the replacement of the slot, together with its settings. The change also affects
// the instances that share the replacement table.
void modelinstance_set_slot_texture(polymodel_instance* pmi, int tmap_index, int slot, int handle);

// Replace the full look of one texture of a model instance with a material from a .mat file, an image, or "invisible".
// Returns false and changes nothing if the engine cannot find the name. The change also affects the instances that share
// the replacement table.
bool modelinstance_apply_material(polymodel_instance* pmi, int tmap_index, const char* name);

// Add a change to the list of a ship that is not in the mission yet. It replaces an earlier change of the same property.
void texture_material_add_change(SCP_vector<texture_material_change>& changes, const texture_material_change& change);

// Scan the maps directory. Parse the .mat files, then build a pseudomaterial for each texture that no .mat file
// defines or references. Both kinds go into the same table. Safe to call more than once.
void texture_material_init();

// Find the definition for a texture name. The name must be lowercase and without extension.
// Returns nullptr if no .mat file defines this name.
const texture_material_def* texture_material_find(const char* name);

// Build a material for a texture name that the table does not have, for example because the image files
// were not on disk at startup. It names the image file and the files with the standard suffixes.
// The caller owns it, and the table does not keep it.
texture_material_def texture_material_make_default(const char* name);

// Find a material that a .mat file defines. A pseudomaterial does not count. Returns nullptr if there is none.
const texture_material_def* texture_material_find_real(const char* name);

// Put a replacement texture into a model_texture_replace.
//   dest        the replacement table of a model instance
//   tmap_index  index of the model texture, that is the index into polymodel::maps
//   slot        the slot that the old texture name matched (a TM_* value)
//   new_name    name of the new texture, without extension
//   new_id      the bitmap that the caller loaded for new_name, REPLACE_WITH_INVISIBLE, or -1
// If the old name matched the diffuse slot and new_name is a material from a .mat file, the new material replaces all
// maps of the model texture: a map that the material does not define is removed, and a color or scalar of the
// material applies, and its animation starts immediately, except the patterns without autostart. In every other case the matched slot changes to new_id. If that is the diffuse slot, the slots
// that an earlier replacement material wrote go back to the maps of the model.
void texture_material_apply_replacement(model_texture_replace& dest, int tmap_index, int slot, const char* new_name, int new_id);

// Remove all replacements of a model texture, together with the settings and the animations that came with them.
void texture_material_clear_replacement(model_texture_replace& dest, int tmap_index);

// Start the animation of a model texture from its first letter, also the patterns without autostart.
void texture_material_trigger_animation(model_texture_replace& dest, int tmap_index);

// Put one map of a material into a model_texture_replace. type is the slot (a TM_* value).
// If owned_color_bitmaps is not null, a color slot gets its own bitmap, and the handle is added to the list.
// The caller must release these with model_release_color_bitmap. The replacement holds its own reference on each
// color bitmap. Otherwise the colors share bitmaps.
void texture_material_apply_slot(model_texture_replace& dest, int tmap_index, int type, const texture_material_def& def, SCP_vector<int>* owned_color_bitmaps = nullptr);

// Get the name that a texture replacement uses for one map of a model texture, in lowercase and without extension.
// For a texture that a .mat file defines, this is the material name, with a suffix for each map other than the diffuse
// map. For any other texture it is the file name of the map. Returns an empty string if the slot has no map.
SCP_string texture_material_get_replace_name(const texture_map& tmap, int type);
