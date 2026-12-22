#include "lab_ui.h"

#include "graphics/2d.h"
#include "graphics/lens_flare.h"
#include "lab/labv2_internal.h"
#include "starfield/starfield.h"

using namespace ImGui;

void LabUi::build_lens_aperture_options(graphics::lens_aperture& ap)
{
	bool changed = false;

	with_TreeNode("Aperture")
	{
		TextDisabled("Shared by ghosts and starburst");

		changed |= SliderInt("Blades", &ap.blades, 2, 16);
		changed |= SliderFloat("Blade rotation", &ap.rotation, 0.0f, 180.0f, "%.1f deg");
		changed |= SliderFloat("Blade curvature", &ap.curvature, -1.0f, 1.0f);
		changed |= SliderFloat("Edge softness", &ap.softness, 0.0f, 0.5f);

		Separator();
		TextDisabled("Rim diffraction grating");
		changed |= SliderFloat("Grating strength", &ap.grating.strength, 0.0f, 1.0f);
		if (ap.grating.strength > 0.0f) {
			changed |= SliderFloat("Grating density", &ap.grating.density, 0.0f, 1.0f);
			changed |= SliderFloat("Grating length", &ap.grating.length, 0.0f, 1.0f);
			changed |= SliderFloat("Grating width", &ap.grating.width, 0.0f, 1.0f);
			changed |= SliderFloat("Grating softness", &ap.grating.softness, 0.0f, 0.5f);
		}

		Separator();
		TextDisabled("Scratches");
		changed |= SliderFloat("Scratch strength", &ap.scratches.strength, 0.0f, 1.0f);
		if (ap.scratches.strength > 0.0f) {
			changed |= SliderFloat("Scratch density", &ap.scratches.density, 0.0f, 1.0f);
			changed |= SliderFloat("Scratch length", &ap.scratches.length, 0.0f, 1.0f);
			changed |= SliderFloat("Scratch width", &ap.scratches.width, 0.0f, 1.0f);
			changed |= SliderFloat("Scratch rotation", &ap.scratches.rotation, 0.0f, 180.0f, "%.1f deg");
			changed |= SliderFloat("Scratch rot variation", &ap.scratches.rotation_variation, 0.0f, 1.0f);
			changed |= SliderFloat("Scratch softness", &ap.scratches.softness, 0.0f, graphics::MAX_LENS_SPECK_SOFTNESS);
		}

		Separator();
		TextDisabled("Dust");
		changed |= SliderFloat("Dust strength", &ap.dust.strength, 0.0f, 1.0f);
		if (ap.dust.strength > 0.0f) {
			changed |= SliderFloat("Dust density", &ap.dust.density, 0.0f, 1.0f);
			changed |= SliderFloat("Dust radius", &ap.dust.radius, 0.0f, 1.0f);
			changed |= SliderFloat("Dust softness", &ap.dust.softness, 0.0f, graphics::MAX_LENS_SPECK_SOFTNESS);
		}

		if (graphics::lens_flare_aperture_edit_pending()) {
			TextDisabled("Rebuilding aperture + starburst...");
		}
		TextDisabled("Grating/scratches/dust add off-axis energy, which the");
		TextDisabled("starburst normalizes against -- expect the core to dim");
		TextDisabled("as they come up. Changes are undone on table reload and");
		TextDisabled("whenever the background changes (same as set-lens-* sexps).");
	}

	if (changed) {
		graphics::lens_flare_overrides().aperture = ap;
		graphics::lens_flare_overrides_changed();
	}
}

void LabUi::build_lens_flare_options()
{
	// The settings do not include the factors of set-lens-flare-strength. The controls write the values
	// back as overrides, and the factors would then apply two times.
	const int active_lens = graphics::lens_flare_active_lens();
	auto& overrides = graphics::lens_flare_overrides();
	graphics::lens_settings settings = graphics::lens_flare_resolve_settings(active_lens, overrides);
	bool settings_changed = false;

	// Write only the override of the control that moved. The other values then still follow the lens that
	// the user selects.
	auto edited = [&settings_changed](bool moved, auto& slot, const auto& value) {
		if (moved) {
			slot = value;
			settings_changed = true;
		}
		return moved;
	};

	auto& tuning = graphics::lens_flare_get_tuning();
	edited(SliderFloat("Ghost brightness", &settings.ghost_brightness, 0.0f, 500.0f, "%.1f",
			   ImGuiSliderFlags_Logarithmic),
		overrides.ghost_brightness, settings.ghost_brightness);
	edited(SliderFloat("Starburst brightness", &settings.starburst_brightness, 0.0f, 10.0f),
		overrides.starburst_brightness, settings.starburst_brightness);
	SliderFloat("HDR headroom (x paper white)", &tuning.hdr_headroom, 0.5f, 8.0f);
	if (Gr_hdr_output_active) {
		TextDisabled("HDR output active: bright flare parts limited to %.1fx paper white", tuning.hdr_headroom);
	} else {
		TextDisabled("SDR output active: HDR headroom has no effect right now");
	}

	Separator();
	const auto lab_lens = graphics::lens_flare_get_lab_lens();

	const char* mission_lens_name = graphics::lens_flare_mission_lens_name();
	SCP_string mission_label = "Mission default (";
	mission_label += (*mission_lens_name != '\0') ? mission_lens_name : "none";
	mission_label += ")";

	const auto* active_system = graphics::lens_flare_get_system(active_lens);
	const char* preview = mission_label.c_str();
	if (lab_lens) {
		preview = (active_system != nullptr) ? active_system->name.c_str() : "None";
	}

	with_Combo("Camera lens", preview)
	{
		if (Selectable(mission_label.c_str(), !lab_lens)) {
			graphics::lens_flare_clear_lab_lens();
		}
		if (Selectable("None", lab_lens && *lab_lens < 0)) {
			graphics::lens_flare_set_lab_lens(-1);
		}
		for (int lens_idx = 0; lens_idx < graphics::lens_flare_num_systems(); lens_idx++) {
			bool is_selected = (lab_lens == lens_idx);

			if (Selectable(graphics::lens_flare_get_system(lens_idx)->name.c_str(), is_selected)) {
				graphics::lens_flare_set_lab_lens(lens_idx);
			}

			if (is_selected)
				SetItemDefaultFocus();
		}
	}

	if (const auto* lens = graphics::lens_flare_get_system(active_lens)) {
		edited(SliderFloat("Lens intensity", &settings.intensity, 0.0f, 10.0f), overrides.intensity,
			settings.intensity);
		edited(Checkbox("Starburst", &settings.starburst), overrides.starburst, settings.starburst);
		if (settings.starburst) {
			edited(SliderFloat("Starburst scale", &settings.starburst_scale, 0.0f, 4.0f, "%.2fx"),
				overrides.starburst_scale, settings.starburst_scale);
			edited(Checkbox("Keep sun bitmap", &settings.keep_sun_bitmap), overrides.keep_sun_bitmap,
				settings.keep_sun_bitmap);
		}
		edited(SliderInt("Max ghosts", &settings.max_ghosts, 0, graphics::MAX_LENS_FLARE_GHOSTS),
			overrides.max_ghosts, settings.max_ghosts);

		// The squeeze and the streak share one override
		graphics::lens_streak& streak = settings.anamorphic.streak;
		bool anamorphic_moved = SliderFloat("Anamorphic squeeze", &settings.anamorphic.squeeze, 1.0f, 3.0f, "%.2fx");
		with_TreeNode("Anamorphic streak")
		{
			TextDisabled("Stays horizontal wherever the sun is");
			anamorphic_moved |= SliderFloat("Streak strength", &streak.strength, 0.0f, 2.0f);
			if (streak.strength > 0.0f) {
				anamorphic_moved |= SliderFloat("Streak length", &streak.length, 0.0f, 4.0f);
				anamorphic_moved |= SliderFloat("Streak thickness", &streak.thickness, 0.001f, 0.2f, "%.3f");
				anamorphic_moved |= ColorEdit3("Streak tint", streak.tint);
			}
		}
		edited(anamorphic_moved, overrides.anamorphic, settings.anamorphic);

		Text("%d of %d ghosts | EFL %.1f mm | f/%.1f | %s",
			MIN(static_cast<int>(lens->ghosts.size()), MAX(settings.max_ghosts, 0)),
			static_cast<int>(lens->ghosts.size()),
			lens->efl,
			lens->efl / (2.0f * lens->entrance_radius),
			settings.starburst ? "starburst" : "no starburst");

		build_lens_aperture_options(settings.aperture);
	} else {
		TextDisabled("No lens mounted: this background renders no physically-based flares");
	}

	if (settings_changed) {
		graphics::lens_flare_overrides_changed();
	}

	Separator();
	build_lens_flare_pass_report();
}

void LabUi::build_lens_flare_pass_report()
{
	const auto& draws = graphics::lens_flare_get_frame_draws();
	if (draws.empty()) {
		TextUnformatted("Last pass: inactive (no visible source, or no lens mounted)");
		return;
	}

	Text("Last pass: %d source(s) drawn", static_cast<int>(draws.size()));
	for (const auto& draw : draws) {
		Text("  Sun (%s): %d instances, visibility %.2f, %.1f deg off-axis",
			stars_get_sun_name(draw.source_index),
			draw.instances,
			draw.visibility,
			draw.off_axis_deg);
	}
}
