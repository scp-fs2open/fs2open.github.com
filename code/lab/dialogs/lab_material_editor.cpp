#include "lab/dialogs/lab_material_editor.h"

#include "lab/dialogs/lab_scalar_curve_editor.h"
#include "lab/labv2_internal.h"
#include "model/modelmaterial.h"

namespace {

struct slot_label {
	int type;
	const char* label;
};

// One entry for each texture slot, in the order of the editor
const slot_label Slot_labels[] = {
	{ TM_BASE_TYPE,       "Diffuse" },
	{ TM_GLOW_TYPE,       "Glow" },
	{ TM_SPECULAR_TYPE,   "Specular" },
	{ TM_NORMAL_TYPE,     "Normal" },
	{ TM_HEIGHT_TYPE,     "Height" },
	{ TM_MISC_TYPE,       "Misc" },
	{ TM_SPEC_GLOSS_TYPE, "Reflect" },
	{ TM_AMBIENT_TYPE,    "AO" },
};

enum class slot_source : int { None, File, Color };

const char* const Source_names[] = { "None", "File", "Color" };

// The edit state of one slot. The text buffer holds the file name while the user types.
struct slot_edit {
	// what the user selected; a slot with the source File can have no file name yet
	slot_source source = slot_source::None;
	bool touched = false;	// true if the user changed the slot; the other slots stay as the object has them
	char file_buffer[NAME_LENGTH] = "";
	scalar_curve_state curve;
};

// The edit state of one material of the model
struct material_edit {
	bool initialized = false;
	bool modified = false;
	bool replaced = false;                       // true if the object replaced a map before the first edit
	texture_material_def original;               // the material that the object shows without edits
	texture_material_def current;                // the material with the edits of the user
	slot_edit slots[TM_NUM_TYPES];

	// what the replacement table held before the first edit, so that Reset can restore it; the edit holds a
	// reference on each saved bitmap
	int saved_handles[TM_NUM_TYPES];
	texture_scalar saved_scalars[TM_NUM_TYPES];
	texture_glow_params saved_glow[TM_NUM_TYPES];
	bool saved_from_material[TM_NUM_TYPES];

	// bitmaps that the current material made for its color slots
	SCP_vector<int> owned_color_bitmaps;
};

// the state belongs to one model instance of the lab; the engine uses the ids of deleted instances again
int Edited_instance = -1;
int Edited_model = -1;
SCP_vector<material_edit> Edits;

void release_owned_bitmaps(material_edit& edit)
{
	for (int handle : edit.owned_color_bitmaps) {
		model_release_color_bitmap(handle);
	}
	edit.owned_color_bitmaps.clear();
}

void release_saved_handles(material_edit& edit)
{
	if (!edit.modified)
		return;

	for (int& handle : edit.saved_handles) {
		// the check skips REPLACE_WITH_INVISIBLE and REPLACE_WITH_NO_MAP
		if (handle >= 0)
			bm_release_ref(handle);
		handle = -1;
	}
}

slot_source get_source(const texture_material_slot& slot)
{
	if (slot.has_color)
		return slot_source::Color;
	return slot.file.empty() ? slot_source::None : slot_source::File;
}

// Start the edit state again from the original material
void restore_original(material_edit& edit)
{
	edit.current = edit.original;
	for (int type = 0; type < TM_NUM_TYPES; type++) {
		auto& state = edit.slots[type];
		const auto& slot = edit.current.maps[type];
		state = slot_edit();
		state.source = get_source(slot);
		strcpy_s(state.file_buffer, slot.file.c_str());
	}
}

// Read the slot of a material back from the replacement table of the object
texture_material_slot read_replaced_slot(const model_texture_replace& replace, int index)
{
	texture_material_slot slot;
	slot.scalar = replace.scalars[index];
	slot.glow = replace.glow_params[index];

	const int handle = replace[index];
	float alpha;
	if (model_get_bitmap_color(handle, &slot.color, &alpha)) {
		slot.has_color = true;
		if (index % TM_NUM_TYPES == TM_SPEC_GLOSS_TYPE)
			slot.gloss = alpha;
		else
			slot.alpha = alpha;
	} else if (bm_is_valid(handle)) {
		slot.file = bm_get_filename(handle);
		slot.file.resize(std::min(slot.file.rfind('.'), slot.file.size()));
	}
	return slot;
}

void init_edit(material_edit& edit, const polymodel* pm, const polymodel_instance* pmi, int tmap_index)
{
	const auto& tmap = pm->maps[tmap_index];

	// the material that the loader used for this texture
	auto def = texture_material_find(tmap.name.c_str());
	edit.original = (def != nullptr) ? *def : texture_material_make_default(tmap.name.c_str());
	edit.original.pseudo = (def != nullptr) && def->pseudo;

	// a file that the loader did not find is not part of the material that the model shows
	for (int type = 0; type < TM_NUM_TYPES; type++) {
		auto& slot = edit.original.maps[type];
		if (!slot.has_color && tmap.textures[type].GetOriginalTexture() < 0) {
			slot.file.clear();
		}

		// the object can already replace this map, for example from ships.tbl
		const int index = tmap_index * TM_NUM_TYPES + type;
		if (pmi->texture_replace != nullptr && (*pmi->texture_replace)[index] != -1) {
			slot = read_replaced_slot(*pmi->texture_replace, index);
			edit.replaced = true;
		}
	}

	restore_original(edit);
	edit.initialized = true;
}

// Make the model instance show the current material of the edit
void apply_edit(material_edit& edit, polymodel_instance* pmi, int tmap_index)
{
	if (pmi->texture_replace == nullptr) {
		pmi->texture_replace = std::make_shared<model_texture_replace>();
	}
	auto& replace = *pmi->texture_replace;

	if (!edit.modified) {
		for (int type = 0; type < TM_NUM_TYPES; type++) {
			int handle = replace[tmap_index * TM_NUM_TYPES + type];
			// the replacement table releases its reference when the material replaces the map, so keep one here
			if (handle >= 0 && bm_add_ref(handle) < 0)
				handle = -1;
			edit.saved_handles[type] = handle;
			edit.saved_scalars[type] = replace.scalars[tmap_index * TM_NUM_TYPES + type];
			edit.saved_glow[type] = replace.glow_params[tmap_index * TM_NUM_TYPES + type];
			edit.saved_from_material[type] = replace.from_material[tmap_index * TM_NUM_TYPES + type];
		}
		edit.modified = true;
	}

	// the new bitmaps replace the old ones, and then nothing uses the old ones
	SCP_vector<int> old_bitmaps = std::move(edit.owned_color_bitmaps);
	edit.owned_color_bitmaps.clear();

	// a slot that the user did not change keeps the map that the object has
	for (int type = 0; type < TM_NUM_TYPES; type++) {
		if (edit.slots[type].touched)
			texture_material_apply_slot(replace, tmap_index, type, edit.current, &edit.owned_color_bitmaps);
	}

	for (int handle : old_bitmaps) {
		model_release_color_bitmap(handle);
	}
}

void reset_edit(material_edit& edit, polymodel_instance* pmi, int tmap_index)
{
	if (edit.modified && pmi->texture_replace != nullptr) {
		auto& replace = *pmi->texture_replace;
		for (int type = 0; type < TM_NUM_TYPES; type++) {
			// the replacement table takes the reference of the edit
			replace.adopt(tmap_index * TM_NUM_TYPES + type, edit.saved_handles[type]);
			edit.saved_handles[type] = -1;
			replace.scalars[tmap_index * TM_NUM_TYPES + type] = edit.saved_scalars[type];
			replace.glow_params[tmap_index * TM_NUM_TYPES + type] = edit.saved_glow[type];
			replace.from_material[tmap_index * TM_NUM_TYPES + type] = edit.saved_from_material[type];
		}
	}

	// without a replacement table, nothing took the saved references
	release_saved_handles(edit);
	release_owned_bitmaps(edit);
	edit.modified = false;
	restore_original(edit);
}

// Show the controls of one slot. Returns true if the user changed the slot.
bool build_slot_editor(texture_material_slot& slot, slot_edit& state, const char* id_prefix, int type)
{
	bool changed = false;
	ImGui::PushID(id_prefix);

	// Color is the last source, so a slot that cannot have a color leaves it out
	const int num_sources = texture_material_slot_allows_color(type) ? IM_ARRAYSIZE(Source_names) : IM_ARRAYSIZE(Source_names) - 1;
	int source = static_cast<int>(state.source);
	if (ImGui::Combo("Source", &source, Source_names, num_sources)) {
		state.source = static_cast<slot_source>(source);
		switch (state.source) {
		case slot_source::None:
			slot.file.clear();
			slot.has_color = false;
			break;
		case slot_source::File:
			slot.has_color = false;
			slot.file = state.file_buffer;
			break;
		case slot_source::Color:
			slot.file.clear();
			slot.has_color = true;
			break;
		}
		changed = true;
	}

	if (slot.has_color) {
		// only the diffuse color can be transparent
		const ImGuiColorEditFlags flags = (type == TM_BASE_TYPE) ? ImGuiColorEditFlags_AlphaPreviewHalf : ImGuiColorEditFlags_NoAlpha;
		float rgba[4] = { slot.color.xyz.x, slot.color.xyz.y, slot.color.xyz.z, slot.alpha };
		if (ImGui::ColorEdit4("Color", rgba, flags)) {
			slot.color.xyz.x = rgba[0];
			slot.color.xyz.y = rgba[1];
			slot.color.xyz.z = rgba[2];
			slot.alpha = rgba[3];
			changed = true;
		}
		if (type == TM_SPEC_GLOSS_TYPE && ImGui::SliderFloat("Gloss", &slot.gloss, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp)) {
			changed = true;
		}
	} else if (state.source == slot_source::File) {
		// the file is loaded when the user leaves the field, not after every key
		ImGui::InputText("File", state.file_buffer, IM_ARRAYSIZE(state.file_buffer));
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			SCP_string name = state.file_buffer;
			auto ext = name.rfind('.');
			if (ext != SCP_string::npos)
				name.resize(ext);
			std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)tolower(c); });

			slot.file = name;
			changed = true;
		}
	}

	// the scalar editor is large, so it is closed until the user opens it
	SCP_string scalar_label;
	sprintf(scalar_label, "Scalar%s###scalar", slot.scalar.IsActive() ? " (animated)" : "");
	with_TreeNode(scalar_label.c_str())
	{
		changed |= build_scalar_curve_editor("curve", slot.scalar, state.curve);
	}

	if (type == TM_GLOW_TYPE) {
		if (ImGui::DragFloat("Intensity", &slot.glow.intensity, 0.05f, 0.0f, 100.0f)) {
			slot.glow.intensity = std::max(slot.glow.intensity, 0.0f);
			changed = true;
		}
		if (ImGui::DragFloat("sRGB multiplier", &slot.glow.srgb_multiplier, 0.05f, 0.0f, 100.0f)) {
			slot.glow.srgb_multiplier = std::max(slot.glow.srgb_multiplier, 0.0f);
			changed = true;
		}
	}

	ImGui::PopID();
	state.touched |= changed;
	return changed;
}

// Show the controls of one material. This is a separate function because a with_TreeNode block inside a different one
// hides the guard variable of the macro, and MSVC reports that as a warning.
void build_material_editor(polymodel* pm, polymodel_instance* pmi, int tmap_index)
{
	auto& edit = Edits[tmap_index];
	if (!edit.initialized)
		init_edit(edit, pm, pmi, tmap_index);

	SCP_string label;
	sprintf(label, "%s%s###material%d", pm->maps[tmap_index].name.c_str(), edit.modified ? " (edited)" : "", tmap_index);

	with_TreeNode(label.c_str())
	{
		const char* kind = edit.original.pseudo ? "built from the texture files" : (texture_material_find_real(pm->maps[tmap_index].name.c_str()) != nullptr ? "defined by a .mat file" : "default");
		ImGui::Text("Material '%s', %s", pm->maps[tmap_index].name.c_str(), kind);
		if (edit.replaced)
			ImGui::TextWrapped("This object replaces one or more maps. The slots show the replacements.");

		bool changed = false;
		for (const auto& entry : Slot_labels) {
			SCP_string slot_id;
			sprintf(slot_id, "slot%d", entry.type);

			ImGui::SeparatorText(entry.label);
			changed |= build_slot_editor(edit.current.maps[entry.type], edit.slots[entry.type], slot_id.c_str(), entry.type);
		}

		if (changed) {
			apply_edit(edit, pmi, tmap_index);
		}

		// the same trigger as in scripts and sexps
		if (ImGui::Button("Trigger animation")) {
			modelinstance_trigger_material_animation(pmi, pm->maps[tmap_index].name.c_str());
		}
		ImGui::SameLine();

		ImGui::BeginDisabled(!edit.modified);
		if (ImGui::Button("Reset material")) {
			reset_edit(edit, pmi, tmap_index);
		}
		ImGui::EndDisabled();
	}
}

} // namespace

void lab_material_editor_reset()
{
	for (auto& edit : Edits) {
		release_saved_handles(edit);
		release_owned_bitmaps(edit);
	}
	Edits.clear();
	Edited_instance = -1;
	Edited_model = -1;
}

void lab_material_editor_build(polymodel* pm, polymodel_instance* pmi)
{
	if (pm == nullptr || pmi == nullptr)
		return;

	// a different model instance has different edits
	if (Edited_instance != pmi->id || Edited_model != pm->id || Edits.size() != static_cast<size_t>(pm->n_textures)) {
		lab_material_editor_reset();
		Edited_instance = pmi->id;
		Edited_model = pm->id;
		Edits.resize(pm->n_textures);
	}

	with_TreeNode("Materials")
	{
		ImGui::TextWrapped("Changes here only affect the object that the lab shows. They are lost when the object changes.");

		for (int i = 0; i < pm->n_textures; i++) {
			build_material_editor(pm, pmi, i);
		}
	}
}
