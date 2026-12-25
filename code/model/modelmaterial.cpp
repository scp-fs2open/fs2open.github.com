#include "model/modelmaterial.h"

#include "bmpman/bmpman.h"
#include "cfile/cfile.h"
#include "cmdline/cmdline.h"
#include "io/timer.h"
#include "math/curve.h"
#include "parse/parselo.h"

#include <algorithm>
#include <cmath>

namespace {

struct mat_keyword {
	int type;
	const char* keyword;
};

// One entry for each texture slot. A file can have the slots in any order.
const mat_keyword Mat_keywords[] = {
	{ TM_BASE_TYPE,       "$Diffuse:" },
	{ TM_GLOW_TYPE,       "$Glow:" },
	{ TM_SPECULAR_TYPE,   "$Specular:" },
	{ TM_NORMAL_TYPE,     "$Normal:" },
	{ TM_HEIGHT_TYPE,     "$Height:" },
	{ TM_MISC_TYPE,       "$Misc:" },
	{ TM_SPEC_GLOSS_TYPE, "$Reflect:" },
	{ TM_AMBIENT_TYPE,    "$AO:" },
};

SCP_unordered_map<SCP_string, texture_material_def> Texture_materials;

// Read the pattern of a +Scalar line and the optional +FPS, +Loop and +Autostart lines. If one is not valid, the scalar stays inactive.
void parse_scalar(texture_scalar& scalar, const char* keyword, const char* filename)
{
	texture_scalar result;
	stuff_string(result.pattern, F_NAME);
	std::transform(result.pattern.begin(), result.pattern.end(), result.pattern.begin(), [](unsigned char c) { return (char)tolower(c); });

	if (optional_string("+FPS:")) {
		stuff_float(&result.fps);
	}
	if (optional_string("+Loop:")) {
		stuff_boolean(&result.loop);
	}
	if (optional_string("+Autostart:")) {
		stuff_boolean(&result.autostart);
	}

	bool valid = true;
	if (!texture_material_pattern_is_valid(result.pattern)) {
		error_display(0, "+Scalar of %s in '%s' needs a pattern of the letters a to z. The scalar is ignored.", keyword, filename);
		valid = false;
	}
	if (result.fps <= 0.0f) {
		error_display(0, "+FPS of %s in '%s' must be greater than zero. The scalar is ignored.", keyword, filename);
		valid = false;
	}

	if (valid) {
		scalar = std::move(result);
	}
}

// Read the curve name of a +Curve line and the optional +Duration, +Loop and +Autostart lines. If one is not valid, the scalar stays inactive.
void parse_curve_scalar(texture_scalar& scalar, const char* keyword, const char* filename)
{
	texture_scalar result;
	SCP_string name;
	stuff_string(name, F_NAME);
	result.curve = curve_get_by_name(name);

	if (optional_string("+Duration:")) {
		stuff_float(&result.duration);
	}
	if (optional_string("+Loop:")) {
		stuff_boolean(&result.loop);
	}
	if (optional_string("+Autostart:")) {
		stuff_boolean(&result.autostart);
	}

	bool valid = true;
	if (!result.IsCurve()) {
		error_display(0, "+Curve of %s in '%s' uses the curve '%s', but curves.tbl does not define it. The curve is ignored.", keyword, filename, name.c_str());
		valid = false;
	}
	if (!std::isfinite(result.duration) || result.duration <= 0.0f) {
		error_display(0, "+Duration of %s in '%s' must be greater than zero. The curve is ignored.", keyword, filename);
		valid = false;
	}

	if (valid) {
		scalar = std::move(result);
	}
}

// Read a color with three or four values in parentheses. Returns true if the color has the fourth value, the alpha.
bool stuff_color(vec3d* color, float* alpha)
{
	required_string("(");
	stuff_vec3d(color);

	ignore_white_space();
	const bool has_alpha = (*Mp != ')');
	if (has_alpha) {
		stuff_float(alpha);
	}

	required_string(")");
	return has_alpha;
}

void parse_texture_material(const char* filename)
{
	try {
		if (!cf_exists_full(filename, CF_TYPE_MAPS)) {
			return;
		}

		// the settings are not for the image of a different mod
		static const SCP_vector<const char*> image_extensions = [] {
			SCP_vector<const char*> list(bm_ext_list, bm_ext_list + BM_NUM_TYPES);
			list.insert(list.end(), bm_ani_ext_list, bm_ani_ext_list + BM_ANI_NUM_TYPES);
			return list;
		}();
		if (cf_is_replaced_by_other_mod(filename, CF_TYPE_MAPS, image_extensions)) {
			mprintf(("TEXTURE MATERIAL: '%s' is ignored, because a mod with a higher priority has an image with the same name.\n", filename));
			return;
		}

		read_file_text(filename, CF_TYPE_MAPS);
		reset_parse();

		texture_material_def def;

		// the file name without the extension is the texture name
		def.name = filename;
		auto dot = def.name.rfind('.');
		if (dot != SCP_string::npos) {
			def.name.resize(dot);
		}
		std::transform(def.name.begin(), def.name.end(), def.name.begin(), [](unsigned char c) { return (char)tolower(c); });

		bool slot_found[TM_NUM_TYPES] = {};

		while (!check_for_eof()) {
			const mat_keyword* found = nullptr;
			for (const auto& entry : Mat_keywords) {
				if (optional_string(entry.keyword)) {
					found = &entry;
					break;
				}
			}
			if (found == nullptr) {
				// this is also the path for an option that is in the wrong slot or in the wrong order
				error_display(0, "Unexpected text '%.32s' in '%s'. The line is ignored.", next_tokens(), filename);
				advance_to_eoln(nullptr);
				continue;
			}
			const auto& kw = *found;

			if (slot_found[kw.type]) {
				error_display(0, "'%s' has more than one %s slot. The last valid slot applies.", filename, kw.keyword);
			}
			slot_found[kw.type] = true;

			texture_material_slot slot;

			// a slot has a file name on the keyword line, or a +Color value on the next line, but not both
			if (!check_for_eoln()) {
				stuff_string(slot.file, F_NAME);

				// the engine adds the extension, so remove one if the author wrote it
				auto ext = slot.file.rfind('.');
				if (ext != SCP_string::npos) {
					slot.file.resize(ext);
				}
				std::transform(slot.file.begin(), slot.file.end(), slot.file.begin(), [](unsigned char c) { return (char)tolower(c); });
			}

			bool has_color_value = false;
			vec3d color = vmd_zero_vector;
			if (optional_string("+Color:")) {
				has_color_value = true;
				if (stuff_color(&color, &slot.alpha) && kw.type != TM_BASE_TYPE) {
					Warning(LOCATION, "The alpha value of %s +Color in '%s' has no effect. Only $Diffuse can be transparent.%s", kw.keyword, filename, kw.type == TM_SPEC_GLOSS_TYPE ? " Use +Gloss for the gloss." : "");
				}
			}

			// a color has no alpha channel, so the gloss of a reflectance color is a separate value
			if (kw.type == TM_SPEC_GLOSS_TYPE && optional_string("+Gloss:")) {
				stuff_float(&slot.gloss);
				if (!has_color_value) {
					Warning(LOCATION, "+Gloss of %s in '%s' has no effect without a +Color value.", kw.keyword, filename);
				}
				if (slot.gloss < 0.0f || slot.gloss > 1.0f) {
					Warning(LOCATION, "+Gloss of %s in '%s' must be in the range 0 to 1. The value is clamped.", kw.keyword, filename);
					CLAMP(slot.gloss, 0.0f, 1.0f);
				}
			}

			// An optional pattern or curve changes the slot with time. The loop reads both in any order, so that a slot
			// with both gets a clear message.
			bool has_pattern = false;
			bool has_curve = false;
			while (true) {
				if (!has_pattern && optional_string("+Scalar:")) {
					has_pattern = true;
					parse_scalar(slot.scalar, kw.keyword, filename);
				} else if (!has_curve && optional_string("+Curve:")) {
					has_curve = true;
					parse_curve_scalar(slot.scalar, kw.keyword, filename);
				} else {
					break;
				}
			}
			if (has_pattern && has_curve) {
				slot.scalar = texture_scalar();
				error_display(0, "%s in '%s' has both a +Scalar and a +Curve value. Use only one. Both are ignored.", kw.keyword, filename);
			}
			if (slot.scalar.IsActive() && kw.type == TM_HEIGHT_TYPE) {
				Warning(LOCATION, "%s of %s in '%s' has no effect. The model shader does not use a height map.", has_curve ? "+Curve" : "+Scalar", kw.keyword, filename);
			}

			// the glow slot has two more settings; they stay at the defaults if the file does not set them
			if (kw.type == TM_GLOW_TYPE) {
				if (optional_string("+Intensity:")) {
					stuff_float(&slot.glow.intensity);
					if (slot.glow.intensity < 0.0f) {
						Warning(LOCATION, "+Intensity of %s in '%s' must not be negative. The value is set to zero.", kw.keyword, filename);
						slot.glow.intensity = 0.0f;
					}
				}
				if (optional_string("+SrgbMultiplier:")) {
					stuff_float(&slot.glow.srgb_multiplier);
					if (slot.glow.srgb_multiplier < 0.0f) {
						Warning(LOCATION, "+SrgbMultiplier of %s in '%s' must not be negative. The value is set to zero.", kw.keyword, filename);
						slot.glow.srgb_multiplier = 0.0f;
					}
				}
			}

			if (has_color_value && !texture_material_slot_allows_color(kw.type)) {
				error_display(0, "%s in '%s' cannot have a +Color value. Use a file name. The slot is ignored.", kw.keyword, filename);
				continue;
			}

			if (has_color_value && !slot.file.empty()) {
				error_display(0, "%s in '%s' has both a file name and a +Color value. Use only one. The slot is ignored.", kw.keyword, filename);
				continue;
			}

			if (has_color_value) {
				if (color.xyz.x < 0.0f || color.xyz.x > 1.0f || color.xyz.y < 0.0f || color.xyz.y > 1.0f || color.xyz.z < 0.0f || color.xyz.z > 1.0f || slot.alpha < 0.0f || slot.alpha > 1.0f) {
					Warning(LOCATION, "%s +Color in '%s' must be in the range 0 to 1. The value is clamped.", kw.keyword, filename);
					CLAMP(color.xyz.x, 0.0f, 1.0f);
					CLAMP(color.xyz.y, 0.0f, 1.0f);
					CLAMP(color.xyz.z, 0.0f, 1.0f);
					CLAMP(slot.alpha, 0.0f, 1.0f);
				}

				slot.has_color = true;
				slot.color = color;
			} else if (slot.file.empty()) {
				error_display(0, "%s in '%s' has no file name and no +Color value. The slot is ignored.", kw.keyword, filename);
				continue;
			}

			// texture_info::LoadTexture rejects names of this length or more
			if (slot.file.size() + 4 >= NAME_LENGTH) {
				Warning(LOCATION, "Texture name '%s' in '%s' is too long and will be ignored.", slot.file.c_str(), filename);
				continue;
			}

			def.maps[kw.type] = std::move(slot);
		}

		// A file without a valid slot must not remove the maps of the texture. It can also be a file of a different
		// program that uses the same extension.
		if (std::all_of(std::begin(def.maps), std::end(def.maps), [](const texture_material_slot& slot) { return slot.empty(); })) {
			mprintf(("TEXTURE MATERIAL: '%s' has no valid slot and is ignored.\n", filename));
			return;
		}

		Texture_materials.insert_or_assign(def.name, std::move(def));
	} catch (const parse::ParseException& e) {
		mprintf(("TEXTURE MATERIAL: Unable to parse '%s'! Error message = %s.\n", filename, e.what()));
	}
}

} // namespace

// Build a material from a texture name and the map files that exist for it
static texture_material_def make_material(const char* name, const SCP_unordered_set<SCP_string>* existing_files)
{
	texture_material_def def;
	def.name = name;
	def.maps[TM_BASE_TYPE].file = name;

	for (const auto& suffix : MODEL_TEXTURE_SUFFIXES) {
		SCP_string map_name = def.name + suffix.second;

		// without a list of files, assume that every map can exist
		if (existing_files == nullptr || existing_files->count(map_name) > 0) {
			def.maps[suffix.first].file = std::move(map_name);
		}
	}

	return def;
}

// The image files in the maps directory, in lowercase and without extension
static SCP_unordered_set<SCP_string> Image_files;

// A filter for cf_get_file_list. It puts the images into Image_files, and it rejects every file, so that cfile does not
// make a list of its own. Only the filter gets the extension of the file.
static int collect_image_file(const char* filename)
{
	SCP_string name = filename;
	const auto dot = name.rfind('.');
	if (dot == SCP_string::npos) {
		return 0;
	}

	auto has_extension = [&](const char* ext) { return !stricmp(name.c_str() + dot, ext); };
	if (std::any_of(bm_ext_list, bm_ext_list + BM_NUM_TYPES, has_extension) || std::any_of(bm_ani_ext_list, bm_ani_ext_list + BM_ANI_NUM_TYPES, has_extension)) {
		name.resize(dot);
		SCP_tolower(name);
		Image_files.insert(std::move(name));
	}
	return 0;
}

// Build a pseudomaterial for each texture file that the real materials do not cover
static void build_pseudo_materials()
{
	// the real materials exclude the files that they name from this pass
	SCP_unordered_set<SCP_string> referenced;
	for (const auto& entry : Texture_materials) {
		for (const auto& slot : entry.second.maps) {
			if (!slot.file.empty()) {
				referenced.insert(slot.file);
			}
		}
	}

	Image_files.clear();
	SCP_vector<SCP_string> unused;
	Get_file_list_filter = collect_image_file; // cf_get_file_list resets this
	cf_get_file_list(unused, CF_TYPE_MAPS, "*", CF_SORT_NONE);
	const SCP_unordered_set<SCP_string> files = std::move(Image_files);

	size_t count = 0;
	for (const auto& name : files) {
		// a real material of this name replaces the files, and a real material that names the file uses it
		if (Texture_materials.count(name) > 0 || referenced.count(name) > 0) {
			continue;
		}

		// texture_info::LoadTexture rejects names of this length or more
		if (name.size() + model_texture_longest_suffix().size() + 4 >= NAME_LENGTH) {
			continue;
		}

		// a map file of another texture is part of that texture's material
		bool is_map_file = false;
		for (const auto& suffix : MODEL_TEXTURE_SUFFIXES) {
			if (name.size() > suffix.second.size() && name.compare(name.size() - suffix.second.size(), SCP_string::npos, suffix.second) == 0
				&& files.count(name.substr(0, name.size() - suffix.second.size())) > 0) {
				is_map_file = true;
				break;
			}
		}
		if (is_map_file) {
			continue;
		}

		auto def = make_material(name.c_str(), &files);
		def.pseudo = true;
		Texture_materials.emplace(name, std::move(def));
		count++;
	}

	mprintf(("TEXTURE MATERIAL: Built %zu pseudomaterials from %zu texture files.\n", count, files.size()));
}

void texture_material_init()
{
	Texture_materials.clear();
	parse_modular_table(NOX("*.mat"), parse_texture_material, CF_TYPE_MAPS);
	build_pseudo_materials();
}

const texture_material_def* texture_material_find_real(const char* name)
{
	if (name == nullptr) {
		return nullptr;
	}

	SCP_string lower_name = name;
	std::transform(lower_name.begin(), lower_name.end(), lower_name.begin(), [](unsigned char c) { return (char)tolower(c); });

	auto def = texture_material_find(lower_name.c_str());
	return (def != nullptr && !def->pseudo) ? def : nullptr;
}

bool texture_material_slot_enabled(int type)
{
	// FRED shows all maps in its texture replacement dialog
	if (Fred_running) {
		return true;
	}

	switch (type) {
	case TM_GLOW_TYPE:
		return Cmdline_glow != 0;
	case TM_SPECULAR_TYPE:
	case TM_SPEC_GLOSS_TYPE:
		return Cmdline_spec != 0;
	case TM_NORMAL_TYPE:
		return Cmdline_normal != 0;
	case TM_HEIGHT_TYPE:
		return Cmdline_height != 0;
	default:
		return true;
	}
}

// Remove the replacement of one slot, together with its settings and its animation
static void clear_slot(model_texture_replace& dest, int index)
{
	dest.clear(index);
	dest.scalars[index] = texture_scalar();
	dest.glow_params[index] = texture_glow_params();
	dest.from_material[index] = false;
	dest.animation_start[index] = TIMESTAMP::invalid();
	dest.animation_triggered[index] = false;
}

void texture_material_clear_replacement(model_texture_replace& dest, int tmap_index)
{
	for (int type = 0; type < TM_NUM_TYPES; type++) {
		clear_slot(dest, tmap_index * TM_NUM_TYPES + type);
	}
}

void texture_material_trigger_animation(model_texture_replace& dest, int tmap_index)
{
	for (int index = tmap_index * TM_NUM_TYPES; index < (tmap_index + 1) * TM_NUM_TYPES; index++) {
		dest.animation_start[index] = _timestamp();
		dest.animation_triggered[index] = true;
	}
}

void texture_material_apply_replacement(model_texture_replace& dest, int tmap_index, int slot, const char* new_name, int new_id)
{
	const int base_index = tmap_index * TM_NUM_TYPES;

	const texture_material_def* def = (new_id == REPLACE_WITH_INVISIBLE || slot != TM_BASE_TYPE) ? nullptr : texture_material_find_real(new_name);
	if (def == nullptr) {
		// a plain texture replaces the whole look of an earlier replacement material, not only its diffuse map
		if (slot == TM_BASE_TYPE) {
			for (int i = base_index; i < base_index + TM_NUM_TYPES; i++) {
				if (dest.from_material[i]) {
					clear_slot(dest, i);
				}
			}
		}

		// the caller keeps its own reference on new_id
		dest.reference(base_index + slot, new_id);
		dest.scalars[base_index + slot] = texture_scalar();
		dest.glow_params[base_index + slot] = texture_glow_params();
		dest.from_material[base_index + slot] = false;
		return;
	}

	for (int type = 0; type < TM_NUM_TYPES; type++) {
		texture_material_apply_slot(dest, tmap_index, type, *def);

		// the animation starts now, but the patterns without autostart wait for a trigger
		dest.animation_start[base_index + type] = _timestamp();
		dest.animation_triggered[base_index + type] = false;
	}
}

void texture_material_apply_slot(model_texture_replace& dest, int tmap_index, int type, const texture_material_def& def, SCP_vector<int>* owned_color_bitmaps)
{
	const int index = tmap_index * TM_NUM_TYPES + type;
	const auto& map = def.maps[type];
	int handle;
	// someone else owns a color bitmap, so the replacement takes its own reference on it
	bool borrowed = false;

	if (!texture_material_slot_enabled(type)) {
		// the model loader does not load this map either
		handle = REPLACE_WITH_INVISIBLE;
	} else if (map.has_color) {
		if (owned_color_bitmaps != nullptr) {
			handle = model_create_color_bitmap(map.color, map.ColorAlpha(type));
			if (handle >= 0) {
				owned_color_bitmaps->push_back(handle);
			}
		} else {
			handle = model_get_shared_color_bitmap(map.color, map.ColorAlpha(type));
		}
		borrowed = true;
	} else if (!map.file.empty()) {
		handle = bm_load_either(map.file.c_str());
	} else {
		// the new material does not define this map, so the old one must not show through
		handle = REPLACE_WITH_INVISIBLE;
	}

	if (handle < 0 && handle != REPLACE_WITH_INVISIBLE) {
		mprintf(("Could not load map %d of replacement material %s\n", type, def.name.c_str()));
		handle = (type == TM_BASE_TYPE) ? -1 : REPLACE_WITH_INVISIBLE;
	}

	if (borrowed && handle >= 0) {
		dest.reference(index, handle);
	} else {
		// the replacement takes the reference from loading; adopt() also keeps REPLACE_WITH_INVISIBLE as it is
		dest.adopt(index, handle);
	}
	dest.scalars[index] = map.scalar;
	dest.glow_params[index] = map.glow;
	dest.from_material[index] = true;
}

SCP_vector<int> texture_material_load_files(const texture_material_def& def)
{
	SCP_vector<int> handles;
	for (int type = 0; type < TM_NUM_TYPES; type++) {
		if (def.maps[type].file.empty() || !texture_material_slot_enabled(type)) {
			continue;
		}
		const int handle = bm_load_either(def.maps[type].file.c_str());
		if (handle >= 0) {
			handles.push_back(handle);
		}
	}
	return handles;
}

float texture_scalar::EvaluateCurve(int elapsed_ms) const
{
	Assertion(SCP_vector_inbounds(Curves, curve), "The curve index %d is not valid!", curve);
	const auto& table_curve = Curves[curve];

	double phase = std::max(0.0, elapsed_ms * 0.001 / duration);
	phase = loop ? std::fmod(phase, 1.0) : std::min(phase, 1.0);

	// a curve can have negative values, but a map cannot
	return std::max(0.0f, table_curve.GetValue(static_cast<float>(phase * table_curve.keyframes.back().pos.x)));
}

bool texture_material_pattern_is_valid(const SCP_string& pattern)
{
	return !pattern.empty() && std::all_of(pattern.begin(), pattern.end(), [](char c) { return c >= 'a' && c <= 'z'; });
}

int texture_material_slot_lookup(const char* name)
{
	const auto names = texture_material_slot_names();
	for (size_t i = 0; i < names.size(); i++) {
		if (!stricmp(names[i].c_str(), name)) {
			return Mat_keywords[i].type;
		}
	}
	return -1;
}

SCP_vector<SCP_string> texture_material_slot_names()
{
	SCP_vector<SCP_string> names;
	for (const auto& entry : Mat_keywords) {
		// remove the "$" and the ":"
		const SCP_string keyword = entry.keyword;
		names.push_back(keyword.substr(1, keyword.size() - 2));
	}
	return names;
}

bool texture_material_change_is_valid(const texture_material_change& change, SCP_string& error)
{
	const auto& value = change.value;

	if (change.slot < 0 || change.slot >= TM_NUM_TYPES) {
		error = "The slot does not exist.";
		return false;
	}

	switch (change.kind) {
	case texture_material_change::Kind::Color:
		if (!texture_material_slot_allows_color(change.slot)) {
			error = "This slot cannot have a color. Use an image.";
			return false;
		}
		if (!std::isfinite(value.color.xyz.x) || !std::isfinite(value.color.xyz.y) || !std::isfinite(value.color.xyz.z) || !std::isfinite(value.ColorAlpha(change.slot))) {
			error = "The color must have finite values.";
			return false;
		}
		break;
	case texture_material_change::Kind::Scalar:
		if (value.scalar.IsCurve()) {
			if (!value.scalar.pattern.empty()) {
				error = "Use a pattern or a curve, but not both.";
				return false;
			}
			if (!SCP_vector_inbounds(Curves, value.scalar.curve)) {
				error = "The curve does not exist.";
				return false;
			}
			if (!std::isfinite(value.scalar.duration) || value.scalar.duration <= 0.0f) {
				error = "The duration must be finite and greater than zero.";
				return false;
			}
		}
		if (!value.scalar.pattern.empty() && !texture_material_pattern_is_valid(value.scalar.pattern)) {
			error = "The pattern must contain only the letters a to z.";
			return false;
		}
		if (!std::isfinite(value.scalar.fps) || value.scalar.fps <= 0.0f) {
			error = "The FPS value must be finite and greater than zero.";
			return false;
		}
		break;
	case texture_material_change::Kind::Glow:
		if (!std::isfinite(value.glow.intensity) || !std::isfinite(value.glow.srgb_multiplier)) {
			error = "The glow settings must have finite values.";
			return false;
		}
		break;
	default:
		break;
	}

	return true;
}

// Return true if a slot has no replacement, so that it shows the map and the settings of the model
static bool slot_is_empty(const model_texture_replace& replace, int index)
{
	return replace[index] == -1 && !replace.from_material[index];
}

// Copy the map and the settings of the model to an empty slot, so that a change does not affect the model
static void copy_model_slot(model_texture_replace& dest, int index, const texture_info& source)
{
	// a slot that already has a replacement keeps it
	if (!slot_is_empty(dest, index)) {
		return;
	}

	const int handle = source.GetTexture();
	vec3d rgb;
	float alpha;
	if (model_get_bitmap_color(handle, &rgb, &alpha)) {
		// the model frees the pixel data of its color, so this slot needs its own bitmap
		dest.adopt(index, model_create_color_bitmap(rgb, alpha));
	} else if (handle >= 0) {
		dest.reference(index, handle);
	}

	dest.scalars[index] = source.GetScalar();
	dest.glow_params[index] = source.GetGlowParams();
}

void modelinstance_set_slot_texture(polymodel_instance* pmi, int tmap_index, int slot, int handle)
{
	auto& dest = modelinstance_get_replacements(pmi);
	const int index = tmap_index * TM_NUM_TYPES + slot;

	if (handle != REPLACE_WITH_INVISIBLE && !bm_is_valid(handle)) {
		clear_slot(dest, index);
		return;
	}

	// the new texture keeps the settings that the slot shows now
	if (slot_is_empty(dest, index)) {
		const auto& source = model_get(pmi->model_num)->maps[tmap_index].textures[slot];
		dest.scalars[index] = source.GetScalar();
		dest.glow_params[index] = source.GetGlowParams();
	}
	dest.reference(index, handle);
}

bool modelinstance_apply_material(polymodel_instance* pmi, int tmap_index, const char* name)
{
	const bool invisible = !stricmp(name, "invisible");
	const int handle = invisible ? REPLACE_WITH_INVISIBLE : bm_load_either(name);
	if (handle == -1 && texture_material_find_real(name) == nullptr) {
		return false;
	}

	texture_material_apply_replacement(modelinstance_get_replacements(pmi), tmap_index, TM_BASE_TYPE, name, handle);

	// the replacement holds its own reference (the check skips REPLACE_WITH_INVISIBLE)
	if (handle >= 0) {
		bm_release_ref(handle);
	}
	return true;
}

// Change some textures of a model in a replacement table
static void change_textures(model_texture_replace& dest, const polymodel* pm, const SCP_vector<int>& tmaps, const texture_material_change& change, int image)
{
	using Kind = texture_material_change::Kind;

	const int slot = (change.kind == Kind::Glow) ? TM_GLOW_TYPE : change.slot;
	for (int tmap_index : tmaps) {
		const int index = tmap_index * TM_NUM_TYPES + slot;
		copy_model_slot(dest, index, pm->maps[tmap_index].textures[slot]);

		switch (change.kind) {
		case Kind::Map:
			if (image >= 0) {
				dest.reference(index, image);
			} else {
				dest.adopt(index, image);
			}
			break;
		case Kind::Color:
			if (texture_material_slot_enabled(slot)) {
				vec3d rgb = change.value.color;
				CLAMP(rgb.xyz.x, 0.0f, 1.0f);
				CLAMP(rgb.xyz.y, 0.0f, 1.0f);
				CLAMP(rgb.xyz.z, 0.0f, 1.0f);
				float alpha = change.value.ColorAlpha(slot);
				CLAMP(alpha, 0.0f, 1.0f);
				// The replacement table owns this bitmap. A shared one would stay in memory, and a script can use many colors.
				dest.adopt(index, model_create_color_bitmap(rgb, alpha));
			} else {
				dest.adopt(index, image);
			}
			break;
		case Kind::Scalar:
			dest.scalars[index] = change.value.scalar.IsActive() ? change.value.scalar : texture_scalar();
			dest.animation_start[index] = _timestamp();
			dest.animation_triggered[index] = false;
			break;
		case Kind::Glow:
			dest.glow_params[index].intensity = std::max(change.value.glow.intensity, 0.0f);
			dest.glow_params[index].srgb_multiplier = std::max(change.value.glow.srgb_multiplier, 0.0f);
			break;
		}

		// a later plain replacement of the texture removes the change
		dest.from_material[index] = true;
	}
}

// Load the image of a change, so that a missing file changes nothing. image gets REPLACE_WITH_INVISIBLE if there is none.
static bool load_change_image(const texture_material_change& change, int& image, SCP_string& error)
{
	image = REPLACE_WITH_INVISIBLE;
	if (change.kind != texture_material_change::Kind::Map || change.value.file.empty() || !texture_material_slot_enabled(change.slot)) {
		return true;
	}

	image = bm_load_either(change.value.file.c_str());
	if (image < 0) {
		error = "The engine cannot load the image '" + change.value.file + "'.";
		return false;
	}
	return true;
}

bool modelinstance_change_material(polymodel_instance* pmi, const texture_material_change& change, SCP_string& error)
{
	if (!texture_material_change_is_valid(change, error)) {
		return false;
	}

	auto pm = model_get(pmi->model_num);
	SCP_vector<int> tmaps;
	for (int i = 0; i < pm->n_textures; i++) {
		if (pm->maps[i].FindOriginalTexture(change.texture.c_str()) >= 0) {
			tmaps.push_back(i);
		}
	}
	if (tmaps.empty()) {
		error = "The model has no texture with this name.";
		return false;
	}

	int image;
	if (!load_change_image(change, image, error)) {
		return false;
	}

	change_textures(modelinstance_get_own_replacements(pmi), pm, tmaps, change, image);

	if (image >= 0) {
		bm_release_ref(image);
	}
	return true;
}

bool modelinstance_change_texture_map(polymodel_instance* pmi, int tmap_index, const texture_material_change& change, SCP_string& error)
{
	int image;
	if (!texture_material_change_is_valid(change, error) || !load_change_image(change, image, error)) {
		return false;
	}

	change_textures(modelinstance_get_replacements(pmi), model_get(pmi->model_num), { tmap_index }, change, image);

	if (image >= 0) {
		bm_release_ref(image);
	}
	return true;
}

void texture_material_add_change(SCP_vector<texture_material_change>& changes, const texture_material_change& change)
{
	changes.erase(std::remove_if(changes.begin(), changes.end(), [&](const texture_material_change& old) {
		return old.kind == change.kind && old.slot == change.slot && old.num_replacements == change.num_replacements && !stricmp(old.texture.c_str(), change.texture.c_str());
	}), changes.end());
	changes.push_back(change);
}

SCP_string texture_material_get_replace_name(const texture_map& tmap, int type)
{
	const int handle = tmap.textures[type].GetOriginalTexture();
	if (!bm_is_valid(handle)) {
		return "";
	}

	SCP_string name;
	if (texture_material_find_real(tmap.mat_name.c_str()) != nullptr) {
		name = tmap.mat_name;
		if (type != TM_BASE_TYPE) {
			name += MODEL_TEXTURE_SUFFIXES.at(type);
		}
	} else {
		name = bm_get_filename(handle);
		name.resize(std::min(name.find('.'), name.size()));
	}

	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)tolower(c); });

	// a texture_replace entry cannot hold a longer name
	return name.size() < MAX_FILENAME_LEN ? name : SCP_string();
}

texture_material_def texture_material_make_default(const char* name)
{
	return make_material(name, nullptr);
}

const texture_material_def* texture_material_find(const char* name)
{
	if (name == nullptr || Texture_materials.empty()) {
		return nullptr;
	}

	auto it = Texture_materials.find(name);
	return it != Texture_materials.end() ? &it->second : nullptr;
}
