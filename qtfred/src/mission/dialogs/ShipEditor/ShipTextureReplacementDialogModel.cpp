#include "ShipTextureReplacementDialogModel.h"

#include "mission/object.h"
#include "model/model.h"
#include "model/modelmaterial.h"

#include <algorithm>

namespace {
const SCP_vector<SCP_string>& get_replaceable_texture_types()
{
	static const SCP_vector<SCP_string> types = []() {
		SCP_vector<SCP_string> out;
		out.reserve(MODEL_TEXTURE_SUFFIXES.size());
		for (const auto& suffix : MODEL_TEXTURE_SUFFIXES) {
			out.emplace_back(suffix.second.substr(1)); // strip leading '-'
		}
		return out;
	}();
	return types;
}

bool is_known_subtexture_type(const SCP_string& type)
{
	return std::any_of(get_replaceable_texture_types().begin(),
		get_replaceable_texture_types().end(),
		[&type](const SCP_string& knownType) { return lcase_equal(type, knownType); });
}
}

namespace fso::fred::dialogs {

ShipTextureReplacementDialogModel::ShipTextureReplacementDialogModel(QObject* parent,
	EditorViewport* viewport,
	bool multi,
	int propObjnum)
	: AbstractDialogModel(parent, viewport), _propObjnum(propObjnum)
{
	initializeData(multi);
}

prop* ShipTextureReplacementDialogModel::getProp() const
{
	if (_propObjnum < 0) {
		return nullptr;
	}

	Assertion(Objects[_propObjnum].type == OBJ_PROP, "Object %d is not a prop", _propObjnum);
	return prop_id_lookup(Objects[_propObjnum].instance);
}

void ShipTextureReplacementDialogModel::initializeData(bool multi)
{
	_multi = multi;
	int duplicate;
	const prop* propp = getProp();
	polymodel* pm = model_get(propp != nullptr ? Prop_info[propp->prop_info_index].model_num
											   : Ship_info[Ships[_editor->cur_ship].ship_info_index].model_num);
	_defaultTextures.clear();
	_defaultTextures.resize(pm->n_textures);
	_currentTextures.clear();
	_currentTextures.resize(pm->n_textures);
	_loadedWithoutSuffix.clear();
	_loadedWithoutSuffix.resize(pm->n_textures);
	_subTypesAvailable.clear();
	_subTypesAvailable.resize(pm->n_textures);
	_replaceMap.clear();
	_replaceMap.resize(pm->n_textures);
	_inheritMap.clear();
	_inheritMap.resize(pm->n_textures);

	// look for textures to populate the list
	for (int i = 0; i < pm->n_textures; i++) {
		// get the name that a replacement uses for this texture, without extension and in lowercase
		const SCP_string texture_name = texture_material_get_replace_name(pm->maps[i], TM_BASE_TYPE);

		// skip blank textures
		if (texture_name.empty())
			continue;

		// check for duplicate textures in list
		duplicate = -1;
		for (size_t k = 0; k < _defaultTextures.size(); k++)
		{
			if (lcase_equal(_defaultTextures[k], texture_name))
			{
				duplicate = static_cast<int>(k);
				break;
			}
		}

		if (duplicate >= 0)
			continue;

		// add it to the field
		_defaultTextures[i] = texture_name;
		_currentTextures[i].insert(std::pair<SCP_string, SCP_string>("main", ""));
		//Get all Available SubTypes
		initSubTypes(pm, i);
	}

	if (!_multi) {
		// Two-pass load: collect mains first so subtype inherit detection (pass 2) compares
		// against a fully-loaded main regardless of entry ordering in Fred_texture_replacements.
		// The type is taken from old_texture's suffix (authoritative... apply() writes
		// "<base>-<type>") rather than from new_texture, which can legitimately contain hyphens.
		struct DeferredSubtype {
			size_t index;
			SCP_string type;
			SCP_string newText;
		};
		SCP_vector<DeferredSubtype> deferred;

		for (const auto& tr : (propp != nullptr ? propp->replacement_textures : Fred_texture_replacements)) {
			if (tr.from_table)
				continue;
			if (propp == nullptr && stricmp(Ships[_editor->cur_ship].ship_name, tr.ship_name) != 0)
				continue;

			SCP_string oldName = tr.old_texture;

			// Direct match -> main entry (old_texture is the bare base name).
			size_t matchIdx = _defaultTextures.size();
			for (size_t i = 0; i < _defaultTextures.size(); i++) {
				if (lcase_equal(_defaultTextures[i], oldName)) {
					matchIdx = i;
					break;
				}
			}
			// The entry can also have the file name of the diffuse map of a .mat file.
			for (size_t i = 0; i < _defaultTextures.size() && matchIdx == _defaultTextures.size(); i++) {
				if (!_defaultTextures[i].empty() && pm->maps[i].FindOriginalTexture(oldName.c_str()) == TM_BASE_TYPE)
					matchIdx = i;
			}
			if (matchIdx < _defaultTextures.size()) {
				_currentTextures[matchIdx]["main"] = tr.new_texture;
				continue;
			}

			// Fall back to stripping the suffix -> subtype entry, also handles old mission
			// files that stored "<base>-<type>" as old_texture.
			auto stripPos = oldName.find_last_of('-');
			if (stripPos == SCP_string::npos)
				continue;
			SCP_string suffix = oldName.substr(stripPos + 1);
			if (!is_known_subtexture_type(suffix))
				continue;
			SCP_string stripped = oldName.substr(0, stripPos);
			for (size_t i = 0; i < _defaultTextures.size(); i++) {
				if (lcase_equal(_defaultTextures[i], stripped)) {
					deferred.push_back({i, suffix, tr.new_texture});
					break;
				}
			}
		}

		for (const auto& d : deferred) {
			const SCP_string& mainName = _currentTextures[d.index]["main"];
			SCP_string inheritedName;
			if (!mainName.empty()) {
				inheritedName = !lcase_equal(mainName, "invisible") ? mainName + "-" + d.type : mainName;
			}

			// The dialog's per-type line edit stores the raw new name without the suffix when
			// not inheriting (getSubMapName re-appends it). Strip a matching trailing suffix so a
			// non-inherited round-trip preserves what the user typed.
			SCP_string typedName = d.newText;
			SCP_string typedSuffix = "-" + d.type;
			if (typedName.size() > typedSuffix.size() &&
				lcase_equal(typedName.substr(typedName.size() - typedSuffix.size()), typedSuffix)) {
				typedName = typedName.substr(0, typedName.size() - typedSuffix.size());
			} else {
				_loadedWithoutSuffix[d.index][d.type] = typedName;
			}

			_currentTextures[d.index][d.type] = typedName;
			_replaceMap[d.index][d.type] = true;
			_inheritMap[d.index][d.type] = !inheritedName.empty() && lcase_equal(d.newText, inheritedName);
		}
	}
	modelChanged();
	_modified = false;
}

void ShipTextureReplacementDialogModel::initSubTypes(polymodel* model, int mapNum)
{
	for (const auto& type : get_replaceable_texture_types()) {
		_subTypesAvailable[mapNum].insert({type, false});
		_currentTextures[mapNum].insert({type, ""});
		_replaceMap[mapNum].insert({type, false});
		_inheritMap[mapNum].insert({type, true});
	}

	// the maps of a .mat file can have any file name, so the slots tell which types there are
	if (texture_material_find_real(model->maps[mapNum].mat_name.c_str()) != nullptr) {
		for (const auto& [tmType, suffix] : MODEL_TEXTURE_SUFFIXES) {
			if (!texture_material_get_replace_name(model->maps[mapNum], tmType).empty())
				_subTypesAvailable[mapNum][suffix.substr(1)] = true;
		}
		return;
	}

	char subMap[MAX_FILENAME_LEN];
	for (int j = 1; j < TM_NUM_TYPES; j++) {
		bm_get_filename(model->maps[mapNum].textures[j].GetOriginalTexture(), subMap);
		char* p = strchr(subMap, '.');
		if (p)
		{
			*p = 0;
		}
		SCP_string subMapClean = subMap;
		SCP_tolower(subMapClean);
		SCP_string type;
		auto npos = subMapClean.find_last_of('-');
		if (npos != SCP_string::npos) {
			type = subMapClean.substr(npos + 1);
		}
		else {
			continue;
		}
		if (!type.empty()) {
			if (type == MODEL_TEXTURE_SUFFIX_TRANS.substr(1)) {
				// transparency map, not a replaceable subtype
			} else {
				if (is_known_subtexture_type(type)) {
					_subTypesAvailable[mapNum][type] = true;
				} else {
					error_display(1, "Invalid Map type %s. Check your model's texture names or get a programmer", type.c_str());
				}
			}
		}
	}
}

bool ShipTextureReplacementDialogModel::apply()
{
	if (query_modified()) {
		// ask before anything is removed, so going back leaves the old entries alone
		SCP_string missing;
		SCP_string too_long;
		for (size_t i = 0; i < getSize(); i++) {
			const auto check = [&missing, &too_long](const SCP_string& name) {
				if (name.size() >= MAX_FILENAME_LEN) {
					too_long += "   " + name + "\n";
				} else if (!name.empty() && !testTexture(name)) {
					missing += "   " + name + "\n";
				}
			};
			// a material that a .mat file defines does not need an image of the same name
			if (texture_material_find_real(_currentTextures[i]["main"].c_str()) == nullptr) {
				check(_currentTextures[i]["main"]);
			}
			for (const auto& type : get_replaceable_texture_types()) {
				check(getSubMapName(i, type));
			}
		}
		if (!too_long.empty()) {
			_viewport->dialogProvider->showButtonDialog(DialogType::Error, "Texture Name Too Long",
				"These names are longer than " + std::to_string(MAX_FILENAME_LEN - 1) + " characters:\n" + too_long,
				{ DialogButton::Ok });
			return false;
		}
		if (!missing.empty() &&
			_viewport->dialogProvider->showButtonDialog(DialogType::Warning, "Missing Texture",
				"FRED was unable to find:\n" + missing + "\nContinue anyway?",
				{ DialogButton::Yes, DialogButton::No }) != DialogButton::Yes) {
			return false;
		}

		// Remove all existing non-table entries for affected ships before writing new ones.
		// This ensures that each save operation is a simple append rather than a remove-and-add,
		// which was causing each type's save to clobber the previous type's entry.
		prop* propp = getProp();
		if (propp != nullptr) {
			_propReplacements.clear();
		} else if (!_multi) {
			remove_texture_replacements(Ships[_editor->cur_ship].ship_name);
		} else {
			object* objp = GET_FIRST(&obj_used_list);
			while (objp != END_OF_LIST(&obj_used_list)) {
				if (((objp->type == OBJ_SHIP) || (objp->type == OBJ_START)) &&
					(objp->flags[Object::Object_Flags::Marked])) {
					remove_texture_replacements(Ships[get_ship_from_obj(objp)].ship_name);
				}
				objp = GET_NEXT(objp);
			}
		}

		for (size_t i = 0; i < getSize(); i++) {
			// naming the original texture is a real entry: it cancels the class's replacement
			if (!_currentTextures[i]["main"].empty()) {
				addReplacement(_defaultTextures[i], _currentTextures[i]["main"]);
			}
			for (const auto& type : get_replaceable_texture_types()) {
				const SCP_string name = getSubMapName(i, type);
				if (!name.empty()) {
					addReplacement(_defaultTextures[i] + "-" + type, name);
				}
			}
			if (propp == nullptr) {
				_editor->missionChanged();
			}
		}
		// so a texture that was added since the mission was loaded is looked for again
		model_clear_missing_replacement_textures();
		if (propp != nullptr) {
			propp->replacement_textures = std::move(_propReplacements);
			prop_apply_replacement_textures(propp);
			_editor->missionChanged();
			return true;
		}
		_editor->missionChanged();

		// Update each affected ship's pmi so the viewport shows what the game will: the class's list, then the
		// ship's own entries (subtype entries are saved as "<base>-<type>", which FindOriginalTexture matches), through the
		// same function the game uses, so an entry naming the original texture cancels the class's here as well
		if (!_multi) {
			auto& shipp = Ships[_editor->cur_ship];
			ship_apply_replacement_textures(&shipp, shipp.ship_info_index);
		} else {
			object* objp = GET_FIRST(&obj_used_list);
			while (objp != END_OF_LIST(&obj_used_list)) {
				if (((objp->type == OBJ_SHIP) || (objp->type == OBJ_START)) &&
					objp->flags[Object::Object_Flags::Marked]) {
					auto& shipp = Ships[get_ship_from_obj(objp)];
					ship_apply_replacement_textures(&shipp, shipp.ship_info_index);
				}
				objp = GET_NEXT(objp);
			}
		}

		return true;
	}
	else {
		return true;
	}
}

void ShipTextureReplacementDialogModel::reject() {}

// Returns the full name of the texture this row's subtype is replaced with, or an empty string if it isn't replaced
SCP_string ShipTextureReplacementDialogModel::getSubMapName(size_t index, const SCP_string& type)
{
	if (!_replaceMap[index][type])
		return "";

	const bool inherit = _inheritMap[index][type];
	const SCP_string& name = _currentTextures[index][inherit ? "main" : type];
	if (name.empty() || lcase_equal(name, "invisible"))
		return name;

	// a mission may name a file without the usual suffix (FRED allows it), so such a name is kept until it is edited
	const auto loaded = _loadedWithoutSuffix[index].find(type);
	if (!inherit && loaded != _loadedWithoutSuffix[index].end() && loaded->second == name)
		return name;

	return name + "-" + type;
}

// Existing entries were already removed at the start of apply(), so this only appends.
void ShipTextureReplacementDialogModel::addReplacement(const SCP_string& oldTexture, const SCP_string& newTexture)
{
	texture_replace tr;
	strcpy_s(tr.old_texture, oldTexture.c_str());
	strcpy_s(tr.new_texture, newTexture.c_str());
	tr.new_texture_id = -1;
	tr.from_table = false;

	if (getProp() != nullptr) {
		// nothing has changed in the mission until apply() hands the list to the prop
		tr.ship_name[0] = '\0';
		_propReplacements.push_back(tr);
		return;
	}

	if (!_multi) {
		strcpy_s(tr.ship_name, Ships[_editor->cur_ship].ship_name);
		Fred_texture_replacements.push_back(tr);
	} else {
		object* objp = GET_FIRST(&obj_used_list);
		while (objp != END_OF_LIST(&obj_used_list)) {
			if (((objp->type == OBJ_SHIP) || (objp->type == OBJ_START)) &&
				(objp->flags[Object::Object_Flags::Marked])) {
				strcpy_s(tr.ship_name, Ships[get_ship_from_obj(objp)].ship_name);
				Fred_texture_replacements.push_back(tr);
			}
			objp = GET_NEXT(objp);
		}
	}
	_editor->missionChanged();
}

bool ShipTextureReplacementDialogModel::testTexture(const SCP_string& fullName)
{
	const int texture = model_load_replacement_texture(fullName.c_str());

	// only checks that it loads; the ship or prop takes its own reference
	if (texture >= 0) {
		bm_release_ref(texture);
	}
	return texture != -1;
}

size_t ShipTextureReplacementDialogModel::getSize() const
{
	return _defaultTextures.size();
}

SCP_string ShipTextureReplacementDialogModel::getDefaultName(size_t index) const
{
	Assertion(index < _defaultTextures.size(), "Texture index out of bounds");
	return _defaultTextures[index];
}

void ShipTextureReplacementDialogModel::setMap(size_t index, const SCP_string& type, const SCP_string& newName)
{
	Assertion(index < _currentTextures.size(), "Texture index out of bounds");
	if (_defaultTextures[index].empty())
		return;
	auto pos = _currentTextures[index].find(type);
	if (pos == _currentTextures[index].end()) {
		error_display(1, "Tried to set non existant map type %s. Get a programmer", type.c_str());
	}
	else {
		modify(_currentTextures[index][type], newName);
	}
}

SCP_string ShipTextureReplacementDialogModel::getMap(size_t index, const SCP_string& type) const
{
	Assertion(index < _currentTextures.size(), "Texture index out of bounds");
	if (_defaultTextures[index].empty())
		return "";
	auto pos = _currentTextures[index].find(type);
	if (pos == _currentTextures[index].end()) {
		error_display(1, "Asked for non existant map type %s. Get a programmer", type.c_str());
		return "";
	}
	else {
		return pos->second;
	}
}

SCP_map<SCP_string, bool> ShipTextureReplacementDialogModel::getSubtypesForMap(size_t index) const
{
	Assertion(index < _currentTextures.size(), "Texture index out of bounds");
	return _subTypesAvailable[index];
}

SCP_map<SCP_string, bool> ShipTextureReplacementDialogModel::getReplace(size_t index) const
{
	Assertion(index < _currentTextures.size(), "Texture index out of bounds");
	return _replaceMap[index];
}

SCP_map<SCP_string, bool> ShipTextureReplacementDialogModel::getInherit(size_t index) const
{
	Assertion(index < _currentTextures.size(), "Texture index out of bounds");
	return _inheritMap[index];
}

void ShipTextureReplacementDialogModel::setReplace(size_t index, const SCP_string& type, bool state)
{
	Assertion(index < _currentTextures.size(), "Texture index out of bounds");
	modify(_replaceMap[index][type], state);
}

void ShipTextureReplacementDialogModel::setInherit(size_t index, const SCP_string& type, bool state)
{
	Assertion(index < _currentTextures.size(), "Texture index out of bounds");
	modify(_inheritMap[index][type], state);
}

} // namespace fso::fred::dialogs
