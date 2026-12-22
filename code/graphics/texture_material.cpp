#include "graphics/texture_material.h"

#include "cfile/cfile.h"
#include "lighting/lighting_profiles.h"
#include "parse/parselo.h"

namespace {

// Keyed by where the file is; node-based, so bitmap entries can keep pointers into it
SCP_unordered_map<SCP_string, texture_material> Texture_materials;

constexpr int MAX_MAT_FILE_LEN = 1024 * 1024;

void parse_glow_value(std::optional<float>& target, const char* key)
{
	float value;
	if (stuff_float(&value, true) != 2)
	{
		error_display(0, "%s needs a number.  Ignoring it.", key);
		advance_to_eoln(nullptr);
		return;
	}
	target = lighting_profiles::check_glow_map_value(value, key);

	SCP_string extra;
	stuff_string(extra, F_RAW);
	if (!extra.empty())
		error_display(0, "Ignoring extra text after %s\n\t%s", key, extra.c_str());
}

void parse_texture_material(texture_material& mat)
{
	while (!check_for_eof())
	{
		if (optional_string("$Glow Map Intensity:"))
		{
			parse_glow_value(mat.glow.intensity, "$Glow Map Intensity:");
		}
		else if (optional_string("$Glow Map HDR Multiplier:"))
		{
			parse_glow_value(mat.glow.hdr_multiplier, "$Glow Map HDR Multiplier:");
		}
		else
		{
			SCP_string line;
			stuff_string(line, F_RAW);
			error_display(0, "Unhandled line in texture material\n\t%s", line.c_str());
		}
	}
}

// Read like an .eff file, so .mat files follow the same encoding rules
void read_texture_material(CFILE* cfp, const char* filename, texture_material& mat)
{
	const int file_len = cfilelength(cfp);

	// an empty file sets nothing, but the parser would reject it
	if (file_len <= 0)
	{
		cfclose(cfp);
		return;
	}

	if (file_len > MAX_MAT_FILE_LEN)
	{
		cfclose(cfp);
		Warning(LOCATION, "%s is larger than %d bytes.  Ignoring it.", filename, MAX_MAT_FILE_LEN);
		return;
	}

	// encrypted text unpacks 7 bytes into 8, and processing can turn one character into two
	const size_t raw_len = static_cast<size_t>(file_len) + file_len / 7 + 16;
	SCP_vector<char> text_raw(raw_len, '\0');
	SCP_vector<char> text(raw_len * 2, '\0');

	try
	{
		PauseParseGuard guard(text.data(), filename);
		read_raw_file_text(cfp, filename, text_raw.data());
		process_raw_file_text(text.data(), text_raw.data());
		parse_texture_material(mat);
	}
	catch (const parse::ParseException& e)
	{
		mprintf(("TEXTURE MATERIAL: Unable to parse '%s'!  Error message = %s.\n", filename, e.what()));
	}
}

} // namespace

const texture_material* texture_material_find(const char* texture_filename, int dir_type, const CFileLocation& texture)
{
	SCP_string name = texture_filename;
	drop_extension(name);
	name += ".mat";

	// another mod's settings weren't made for this texture
	const auto location = cf_find_file_location(name.c_str(), dir_type, static_cast<uint32_t>(CF_LOCATION_ALL), &texture);
	if (!location.found)
		return nullptr;

	const auto key = location.full_name + '|' + std::to_string(location.offset);
	const auto found = Texture_materials.find(key);
	if (found != Texture_materials.end())
		return &found->second;

	CFILE* cfp = cfopen_special(location, "rb", dir_type);
	if (cfp == nullptr)
		return nullptr;

	texture_material mat;
	read_texture_material(cfp, name.c_str(), mat);

	mprintf(("TEXTURE MATERIAL: Using '%s' from '%s'\n", name.c_str(), location.full_name.c_str()));
	return &Texture_materials.emplace(key, mat).first->second;
}

void texture_material_reset()
{
	Texture_materials.clear();
}

float texture_glow_intensity(const texture_glow_settings& glow)
{
	return glow.intensity.value_or(lighting_profiles::current_glow_map_intensity());
}

float texture_glow_hdr_multiplier(const texture_glow_settings& glow)
{
	return glow.hdr_multiplier.value_or(
		lighting_profiles::current_glow_map_hdr_multiplier(texture_glow_intensity(glow)));
}
