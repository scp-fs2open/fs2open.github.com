#include "lens_flare.h"
#include "lens_flare_internal.h"

#include "cfile/cfile.h"
#include "def_files/def_files.h"
#include "globalincs/utility.h"
#include "parse/parselo.h"

#include <utility>

// lens_flares.tbl / *-lens.tbm parsing. The header of lens_flares.tbl documents the syntax.

namespace graphics {
namespace {

// parse_modular_table() takes a plain function pointer, so the callback gets its targets from
// here. Only lens_flare_parse_tables() sets them.
SCP_vector<lens_system>* Parse_systems = nullptr;
SCP_string* Parse_default_name = nullptr;

// Skip the rest of a lens entry that has an error. The parse continues at the next entry.
void skip_lens_entry() { skip_to_start_of_string_either("$Name:", "#End"); }

void parse_lens_table_core()
{
	Assertion(Parse_systems != nullptr && Parse_default_name != nullptr,
		"Lens tables parsed outside lens_flare_parse_tables()!");
	auto& systems = *Parse_systems;
	auto& default_name = *Parse_default_name;

	reset_parse();

	SCP_vector<SCP_string> names_in_file;

	required_string("#Lens Systems");

	// <none> clears the default of an earlier table
	if (optional_string("$Default Lens:")) {
		stuff_string(default_name, F_NAME);
		if (!stricmp(default_name.c_str(), LENS_NAME_NONE)) {
			default_name.clear();
		}
	}

	while (optional_string("$Name:")) {
		SCP_string name;
		stuff_string(name, F_NAME);

		// With +override, the entry changes only the values that it gives. Without it, the entry
		// is a complete definition.
		const bool overriding = optional_string("+override") != 0;

		const int existing = find_item_with_string(systems, &lens_system::name, name);

		const bool duplicate_in_file = SCP_vector_contains_lcase(names_in_file, name);
		if (duplicate_in_file && !overriding) {
			error_display(0,
				"Lens system '%s' is defined twice in this table; the second entry replaces the first. Use "
				"+override to change only some values of a lens.",
				name.c_str());
		}
		if (!duplicate_in_file) {
			names_in_file.push_back(name);
		}

		lens_system ls;
		if (overriding) {
			if (existing >= 0) {
				ls = systems[existing];
			} else {
				error_display(0,
					"Lens system '%s': +override names a lens no earlier table defines; reading this entry as a "
					"new lens system instead",
					name.c_str());
			}
		}
		ls.name = name;

		if (optional_string("$Entrance Pupil Radius:")) {
			stuff_float(&ls.entrance_radius);
		}
		if (optional_string("$Aperture Radius:")) {
			stuff_float(&ls.aperture_radius);
		}
		if (optional_string("$Sensor Width:")) {
			stuff_float(&ls.sensor_width);
		}
		if (optional_string("$Anamorphic Squeeze:")) {
			stuff_float(&ls.anamorphic.squeeze);
		}
		if (optional_string("$Anamorphic Streak:")) {
			stuff_float(&ls.anamorphic.streak.strength);
			if (optional_string("+Length:")) {
				stuff_float(&ls.anamorphic.streak.length);
			}
			if (optional_string("+Thickness:")) {
				stuff_float(&ls.anamorphic.streak.thickness);
			}
			if (optional_string("+Tint:")) {
				float rgb[3] = {1.0f, 1.0f, 1.0f};
				size_t count = stuff_float_list(rgb, 3);
				if (count != 3) {
					error_display(0, "Lens system '%s': +Tint: needs ( r, g, b )", ls.name.c_str());
				}
				ls.anamorphic.streak.tint[0] = rgb[0];
				ls.anamorphic.streak.tint[1] = rgb[1];
				ls.anamorphic.streak.tint[2] = rgb[2];
			}
		}
		if (optional_string("$Coating Wavelength:")) {
			stuff_float(&ls.coating_wavelength);
		}
		if (optional_string("$Aperture Blades:")) {
			stuff_int(&ls.aperture.blades);
			if (ls.aperture.blades > MAX_LENS_APERTURE_BLADES) {
				error_display(0, "Lens system '%s': $Aperture Blades: %d is more than the maximum of %d",
					ls.name.c_str(), ls.aperture.blades, MAX_LENS_APERTURE_BLADES);
				ls.aperture.blades = MAX_LENS_APERTURE_BLADES;
			}
		}
		if (optional_string("+Blade Rotation:")) {
			stuff_float(&ls.aperture.rotation);
		}
		if (optional_string("+Blade Curvature:")) {
			stuff_float(&ls.aperture.curvature);
		}
		if (optional_string("+Edge Softness:")) {
			stuff_float(&ls.aperture.softness);
		}
		if (optional_string("$Aperture Grating:")) {
			stuff_float(&ls.aperture.grating.strength);
			if (optional_string("+Density:")) {
				stuff_float(&ls.aperture.grating.density);
			}
			if (optional_string("+Length:")) {
				stuff_float(&ls.aperture.grating.length);
			}
			if (optional_string("+Width:")) {
				stuff_float(&ls.aperture.grating.width);
			}
			if (optional_string("+Softness:")) {
				stuff_float(&ls.aperture.grating.softness);
			}
		}
		if (optional_string("$Aperture Scratches:")) {
			stuff_float(&ls.aperture.scratches.strength);
			if (optional_string("+Density:")) {
				stuff_float(&ls.aperture.scratches.density);
			}
			if (optional_string("+Length:")) {
				stuff_float(&ls.aperture.scratches.length);
			}
			if (optional_string("+Width:")) {
				stuff_float(&ls.aperture.scratches.width);
			}
			if (optional_string("+Rotation:")) {
				stuff_float(&ls.aperture.scratches.rotation);
			}
			if (optional_string("+Rotation Variation:")) {
				stuff_float(&ls.aperture.scratches.rotation_variation);
			}
			if (optional_string("+Softness:")) {
				stuff_float(&ls.aperture.scratches.softness);
			}
		}
		if (optional_string("$Aperture Dust:")) {
			stuff_float(&ls.aperture.dust.strength);
			if (optional_string("+Density:")) {
				stuff_float(&ls.aperture.dust.density);
			}
			if (optional_string("+Radius:")) {
				stuff_float(&ls.aperture.dust.radius);
			}
			if (optional_string("+Softness:")) {
				stuff_float(&ls.aperture.dust.softness);
			}
		}
		if (optional_string("$Starburst:")) {
			stuff_boolean(&ls.starburst);
		}
		if (optional_string("+Starburst Scale:")) {
			stuff_float(&ls.starburst_scale);
		}
		if (optional_string("+Keep Sun Bitmap:")) {
			stuff_boolean(&ls.keep_sun_bitmap);
		}
		if (optional_string("$Intensity:")) {
			stuff_float(&ls.intensity);
		}
		if (optional_string("$Max Ghosts:")) {
			stuff_int(&ls.max_ghosts);
		}

		// A stack always replaces the full prescription, also with +override
		if (optional_string("$Lens Stack Start:")) {
			ls.surfaces.clear();

			while (true) {
				if (optional_string("$Surface:")) {
					float vals[3] = {0.0f, 0.0f, 1.0f};
					size_t count = stuff_float_list(vals, 3);
					if (count != 3) {
						error_display(0, "Lens system '%s': $Surface: needs ( radius, thickness, index )",
							ls.name.c_str());
					}
					lens_surface s;
					s.radius = vals[0];
					s.thickness = vals[1];
					s.n = vals[2];
					if (optional_string("+Abbe:")) {
						stuff_float(&s.abbe);
					}
					if (optional_string("+Coating Wavelength:")) {
						stuff_float(&s.coating_wavelength);
					}
					ls.surfaces.push_back(s);
				} else if (optional_string("$Stop:")) {
					float d = 0.0f;
					size_t count = stuff_float_list(&d, 1);
					if (count != 1) {
						error_display(0, "Lens system '%s': $Stop: needs ( thickness )", ls.name.c_str());
					}
					lens_surface s;
					s.thickness = d;
					s.is_stop = true;
					ls.surfaces.push_back(s);
				} else {
					break;
				}
			}

			// optional_string() matches a prefix, so test the form with a colon first
			if (!optional_string("$Lens Stack End:") && !optional_string("$Lens Stack End")) {
				error_display(0,
					"Lens system '%s' will be ignored: $Lens Stack Start: is never closed by $Lens Stack End",
					ls.name.c_str());
				skip_lens_entry();
				continue;
			}
		} else if (check_for_string("$Surface:") || check_for_string("$Stop:")) {
			error_display(0,
				"Lens system '%s' will be ignored: surfaces must be wrapped in $Lens Stack Start: ... $Lens Stack End",
				ls.name.c_str());
			skip_lens_entry();
			continue;
		}

		if (!lens_flare_precompute(ls)) {
			if (existing >= 0 && !overriding) {
				// Most likely an entry that sets only some values and forgot +override
				error_display(0,
					"Lens system '%s' has an unusable prescription and will be ignored; the earlier definition "
					"stays. To change only some values of an existing lens, add +override after $Name:.",
					ls.name.c_str());
			} else {
				error_display(0, "Lens system '%s' has an unusable prescription and will be ignored", ls.name.c_str());
			}
			continue;
		}

		if (existing >= 0) {
			if (!overriding) {
				mprintf(("Lens system '%s' replaces the earlier definition completely (no +override)\n",
					ls.name.c_str()));
			}
			systems[existing] = std::move(ls);
		} else {
			systems.push_back(std::move(ls));
		}
	}

	required_string("#End");
}

void parse_lens_table_file(const char* filename)
{
	try {
		if (filename == nullptr) {
			read_file_text_from_default(defaults_get_file("lens_flares.tbl"));
		} else {
			read_file_text(filename, CF_TYPE_TABLES);
		}
		parse_lens_table_core();
	} catch (const parse::ParseException& e) {
		mprintf(("Unable to parse '%s'!  Error message = %s.\n", (filename != nullptr) ? filename : "<default lens_flares.tbl>", e.what()));
	}
}

} // namespace

void lens_flare_parse_tables(SCP_vector<lens_system>& systems, SCP_string& default_lens_name)
{
	Parse_systems = &systems;
	Parse_default_name = &default_lens_name;

	if (cf_exists_full("lens_flares.tbl", CF_TYPE_TABLES)) {
		parse_lens_table_file("lens_flares.tbl");
	} else {
		parse_lens_table_file(nullptr);
	}

	parse_modular_table("*-lens.tbm", [](const char* filename) { parse_lens_table_file(filename); });

	Parse_systems = nullptr;
	Parse_default_name = nullptr;
}

} // namespace graphics
