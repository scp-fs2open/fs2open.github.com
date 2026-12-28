#include "lab/agent/lab_agent_settings.h"

#include "graphics/2d.h"
#include "graphics/shadows.h"
#include "graphics/ssao.h"
#include "lab/manager/lab_manager.h"
#include "lighting/lighting_profiles.h"
#include "mission/missionparse.h"
#include "nebula/volumetrics.h"
#include "ship/ship.h"
#include "starfield/starfield.h"

#include <cmath>

namespace ltp = lighting_profiles;

namespace {

int find_index(const SCP_vector<SCP_string>& values, const SCP_string& name)
{
	for (size_t i = 0; i < values.size(); ++i) {
		if (lcase_equal(values[i], name)) {
			return sz2i(i);
		}
	}
	return -1;
}

SCP_string join(const SCP_vector<SCP_string>& values)
{
	SCP_string result;
	for (const auto& value : values) {
		if (!result.empty()) {
			result += ", ";
		}
		result += value;
	}
	return result;
}

const std::array<ltp::TonemapperAlgorithm, 9> Tonemappers = {ltp::TonemapperAlgorithm::Linear,
	ltp::TonemapperAlgorithm::Uncharted,
	ltp::TonemapperAlgorithm::Aces,
	ltp::TonemapperAlgorithm::Aces_Approx,
	ltp::TonemapperAlgorithm::Cineon,
	ltp::TonemapperAlgorithm::Reinhard_Jodie,
	ltp::TonemapperAlgorithm::Reinhard_Extended,
	ltp::TonemapperAlgorithm::PPC,
	ltp::TonemapperAlgorithm::PPC_RGB};

const std::array<int, 4> Ssao_sample_counts = {0, 4, 8, 16};

} // namespace

json_t* lab_agent_json_string(const SCP_string& text)
{
	json_t* result = json_stringn(text.c_str(), text.size());
	if (result != nullptr) {
		return result;
	}

	SCP_string ascii = text;
	for (auto& c : ascii) {
		if (static_cast<unsigned char>(c) >= 128) {
			c = '?';
		}
	}
	return json_stringn(ascii.c_str(), ascii.size());
}

json_t* LabAgentSetting::toJson() const
{
	const double value = get();

	switch (type) {
	case Type::Bool:
		return json_boolean(value != 0.0);
	case Type::Int:
		return json_integer(std::lround(value));
	case Type::Float:
		return std::isfinite(value) ? json_real(value) : json_null();
	case Type::Enum: {
		const auto index = static_cast<int>(std::lround(value));
		return SCP_vector_inbounds(values, index) ? lab_agent_json_string(values[index]) : json_null();
	}
	}

	return json_null();
}

double LabAgentSetting::fromJson(const json_t* value) const
{
	SCP_string message;

	switch (type) {
	case Type::Bool:
		if (!json_is_boolean(value)) {
			throw LabAgentError("The setting '" + name + "' must be true or false.");
		}
		return json_is_true(value) ? 1.0 : 0.0;

	case Type::Int:
	case Type::Float: {
		const bool correct_type = (type == Type::Int) ? json_is_integer(value) : json_is_number(value);
		// The limits of a float are float values, so compare at that precision. 0.05 is less than 0.05f.
		const double number = (type == Type::Float) ? static_cast<float>(json_number_value(value)) : json_number_value(value);
		if (!correct_type || number < min || number > max) {
			sprintf(message, "The setting '%s' must be %s from %g to %g.", name.c_str(),
				(type == Type::Int) ? "an integer" : "a number", min, max);
			throw LabAgentError(message);
		}
		return number;
	}

	case Type::Enum: {
		const int index = json_is_string(value) ? find_index(values, json_string_value(value)) : -1;
		if (index < 0) {
			throw LabAgentError("The setting '" + name + "' must be one of these strings: " + join(values) + ".");
		}
		return index;
	}
	}

	return 0.0;
}

LabAgentSetting& LabAgentSetting::availableIf(std::function<bool()> condition)
{
	available = std::move(condition);
	return *this;
}

LabAgentSetting& LabAgentSetting::resetWith(std::function<double()> default_value)
{
	reset_source = ResetSource::Callback;
	get_default = std::move(default_value);
	return *this;
}

LabAgentSetting& LabAgentSetting::noReset()
{
	reset_source = ResetSource::None;
	return *this;
}

LabAgentSettings::LabAgentSettings(LabManager& lab)
{
	// The order is important: apply() and reset() use it. A lighting profile replaces the light settings, so it comes first.
	addLightSettings(lab);
	addRenderFlags(lab);
	addShadowSettings();
	addSsaoSettings();
	addVolumetricSettings();

	for (const auto& setting : m_settings) {
		m_initial_values.push_back(setting.isAvailable() ? setting.get() : 0.0);
	}
}

json_t* LabAgentSettings::describe() const
{
	static const char* type_names[] = {"bool", "int", "float", "enum"};

	json_t* result = json_array();
	for (const auto& setting : m_settings) {
		json_t* entry = json_object();
		json_object_set_new(entry, "name", lab_agent_json_string(setting.name));
		json_object_set_new(entry, "type", json_string(type_names[static_cast<int>(setting.type)]));
		json_object_set_new(entry, "description", lab_agent_json_string(setting.description));

		if (setting.type == LabAgentSetting::Type::Int || setting.type == LabAgentSetting::Type::Float) {
			json_object_set_new(entry, "min", json_real(setting.min));
			json_object_set_new(entry, "max", json_real(setting.max));
		} else if (setting.type == LabAgentSetting::Type::Enum) {
			json_t* values = json_array();
			for (const auto& value : setting.values) {
				json_array_append_new(values, lab_agent_json_string(value));
			}
			json_object_set_new(entry, "values", values);
		}

		json_object_set_new(entry, "available", json_boolean(setting.isAvailable()));
		if (setting.isAvailable()) {
			json_object_set_new(entry, "value", setting.toJson());
		}
		json_array_append_new(result, entry);
	}
	return result;
}

json_t* LabAgentSettings::values() const
{
	json_t* result = json_object();
	for (const auto& setting : m_settings) {
		if (setting.isAvailable()) {
			json_object_set_new(result, setting.name.c_str(), setting.toJson());
		}
	}
	return result;
}

void LabAgentSettings::apply(json_t* changes) const
{
	for (const auto& [name, value] : json::object_range(changes)) {
		const auto it = std::find_if(m_settings.begin(), m_settings.end(), [name = name](const LabAgentSetting& setting) {
			return setting.name == name;
		});
		if (it == m_settings.end()) {
			throw LabAgentError("The setting '" + SCP_string(name) + "' does not exist. Use the command 'list' with the kind 'settings'.");
		}
		if (!it->isAvailable()) {
			throw LabAgentError("The setting '" + SCP_string(name) + "' is not available now. " + it->description);
		}
		it->fromJson(value);
	}

	for (const auto& setting : m_settings) {
		if (const auto* value = json_object_get(changes, setting.name.c_str())) {
			setting.set(setting.fromJson(value));
		}
	}
}

void LabAgentSettings::reset() const
{
	for (size_t i = 0; i < m_settings.size(); ++i) {
		const auto& setting = m_settings[i];
		if (!setting.isAvailable()) {
			continue;
		}
		switch (setting.reset_source) {
		case LabAgentSetting::ResetSource::LabStart:
			setting.set(m_initial_values[i]);
			break;
		case LabAgentSetting::ResetSource::Callback:
			setting.set(setting.get_default());
			break;
		case LabAgentSetting::ResetSource::None:
			break;
		}
	}
}

LabAgentSetting& LabAgentSettings::addBool(const char* name, const char* description, std::function<bool()> get, std::function<void(bool)> set)
{
	LabAgentSetting setting;
	setting.name = name;
	setting.description = description;
	setting.type = LabAgentSetting::Type::Bool;
	setting.get = [get = std::move(get)]() { return get() ? 1.0 : 0.0; };
	setting.set = [set = std::move(set)](double value) { set(value != 0.0); };
	m_settings.push_back(std::move(setting));
	return m_settings.back();
}

LabAgentSetting& LabAgentSettings::addInt(const char* name, const char* description, int min, int max, std::function<int()> get, std::function<void(int)> set)
{
	LabAgentSetting setting;
	setting.name = name;
	setting.description = description;
	setting.type = LabAgentSetting::Type::Int;
	setting.min = min;
	setting.max = max;
	setting.get = [get = std::move(get)]() { return static_cast<double>(get()); };
	setting.set = [set = std::move(set)](double value) { set(static_cast<int>(std::lround(value))); };
	m_settings.push_back(std::move(setting));
	return m_settings.back();
}

LabAgentSetting& LabAgentSettings::addFloat(const char* name, const char* description, float min, float max, std::function<float()> get, std::function<void(float)> set)
{
	LabAgentSetting setting;
	setting.name = name;
	setting.description = description;
	setting.type = LabAgentSetting::Type::Float;
	setting.min = min;
	setting.max = max;
	setting.get = [get = std::move(get)]() { return static_cast<double>(get()); };
	setting.set = [set = std::move(set)](double value) { set(static_cast<float>(value)); };
	m_settings.push_back(std::move(setting));
	return m_settings.back();
}

LabAgentSetting& LabAgentSettings::addEnum(const char* name, const char* description, SCP_vector<SCP_string> values, std::function<int()> get, std::function<void(int)> set)
{
	auto& setting = addInt(name, description, 0, 0, std::move(get), std::move(set));
	setting.type = LabAgentSetting::Type::Enum;
	setting.values = std::move(values);
	return setting;
}

void LabAgentSettings::addRenderFlags(LabManager& lab)
{
	struct FlagSetting {
		const char* name;
		LabRenderFlag flag;
		bool inverted;
		const char* description;
	};
	static const FlagSetting flags[] = {
		{"full_detail", LabRenderFlag::ShowFullDetail, false, "Always use the highest detail level."},
		{"thrusters", LabRenderFlag::ShowThrusters, false, "Show thrusters. A change of the object type sets this again."},
		{"afterburners", LabRenderFlag::ShowAfterburners, false, "Show afterburners. For ships only."},
		{"weapon_models", LabRenderFlag::ShowWeapons, false, "Show external weapon models. For ships only."},
		{"insignia", LabRenderFlag::ShowInsignia, false, "Show the insignia. For ships only."},
		{"damage_lightning", LabRenderFlag::ShowDamageLightning, false, "Show damage lightning. For ships only."},
		{"subsystem_movement", LabRenderFlag::MoveSubsystems, false, "Rotate and move the subsystems. For ships only."},
		{"glowpoints", LabRenderFlag::NoGlowpoints, true, "Show the glow points."},
		{"diffuse_map", LabRenderFlag::NoDiffuseMap, true, "Use the diffuse map."},
		{"glow_map", LabRenderFlag::NoGlowMap, true, "Use the glow map."},
		{"specular_map", LabRenderFlag::NoSpecularMap, true, "Use the specular map."},
		{"reflection_map", LabRenderFlag::NoReflectMap, true, "Use the reflection map."},
		{"environment_map", LabRenderFlag::NoEnvMap, true, "Use the environment map."},
		{"normal_map", LabRenderFlag::NoNormalMap, true, "Use the normal map."},
		{"height_map", LabRenderFlag::NoHeightMap, true, "Use the height map."},
		{"misc_map", LabRenderFlag::NoMiscMap, true, "Use the misc map. For ships only."},
		{"ao_map", LabRenderFlag::NoAOMap, true, "Use the ambient occlusion map."},
		{"post_processing", LabRenderFlag::HidePostProcessing, true, "Use post-processing."},
		{"particles", LabRenderFlag::NoParticles, true, "Move and create particles."},
		{"wireframe", LabRenderFlag::ShowWireframe, false, "Show the model as a wireframe."},
		{"orthographic", LabRenderFlag::UseOrthographicProjection, false, "Use an orthographic projection."},
		{"lighting", LabRenderFlag::NoLighting, true, "Light the object. The background 'None' always has no lighting."},
		{"emissive_lighting", LabRenderFlag::ShowEmissiveLighting, false, "Use emissive lighting."},
	};

	for (const auto& entry : flags) {
		const auto flag = entry.flag;
		const bool inverted = entry.inverted;
		auto& setting = addBool(entry.name, entry.description,
			[&lab, flag, inverted]() { return lab.Renderer->getRenderFlag(flag) != inverted; },
			[&lab, flag, inverted](bool value) { lab.Renderer->setRenderFlag(flag, value != inverted); });
		if (flag == LabRenderFlag::ShowThrusters) {
			// See LabManager::changeDisplayedObject()
			setting.resetWith([&lab]() { return lab.CurrentMode == LabMode::Weapon ? 1.0 : 0.0; });
		}
	}

	addBool("model_rotation", "Turn the object continuously.",
		[&lab]() { return lab.Flags[ManagerFlags::ModelRotationEnabled]; },
		[&lab](bool value) { lab.Flags.set(ManagerFlags::ModelRotationEnabled, value); });
	addBool("weapon_lifetime", "Let a weapon reach the end of its lifetime.",
		[&lab]() { return lab.AllowWeaponDestruction; },
		[&lab](bool value) { lab.AllowWeaponDestruction = value; });
	addBool("orientation_widget", "Show the orientation cube when the UI is visible.",
		[&lab]() { return lab.Renderer->getShowOrientationWidget(); },
		[&lab](bool value) { lab.Renderer->setShowOrientationWidget(value); });
	addBool("ui_visible", "Show the lab windows and text. A screenshot hides them by default.",
		[&lab]() { return !lab.Renderer->getUiHidden(); },
		[&lab](bool value) { lab.Renderer->setUiHidden(!value); });

	SCP_vector<SCP_string> team_colors = {LAB_TEAM_COLOR_NONE};
	for (const auto& team : Team_Colors) {
		team_colors.push_back(team.first);
	}
	addEnum("team_color", "The team color of the ship. A new ship sets this to its default.", team_colors,
		[&lab, team_colors]() { return find_index(team_colors, lab.Renderer->getCurrentTeamColor()); },
		[&lab, team_colors](int index) {
			lab.Renderer->setTeamColor(SCP_vector_inbounds(team_colors, index) ? team_colors[index] : LAB_TEAM_COLOR_NONE);
		})
		.resetWith([&lab, team_colors]() {
			// Only a new ship changes the team color
			const auto& name = lab.isSafeForShips() ? Ship_info[lab.CurrentClass].default_team_name : lab.Renderer->getCurrentTeamColor();
			return std::max(find_index(team_colors, name), 0);
		});
}

void LabAgentSettings::addLightSettings(LabManager& lab)
{
	const auto profiles = ltp::list_profiles();
	addEnum("lighting_profile", "The lighting profile. It replaces the light, exposure, tonemapper and SSAO radius settings.", profiles,
		[profiles]() { return find_index(profiles, ltp::current()->name); },
		[profiles](int index) {
			if (SCP_vector_inbounds(profiles, index)) {
				ltp::switch_to(profiles[index]);
			}
		})
		.resetWith([&lab, profiles]() { return find_index(profiles, lab.Renderer->backgroundLightingProfile); });

	// The profile owns these values, so its reset is sufficient
	addFloat("light_factor", "Light brightness.", 0.0f, 10.0f, ltp::lab_get_light, ltp::lab_set_light).noReset();
	addFloat("ambient_factor", "Ambient light factor.", 0.0f, 10.0f, ltp::lab_get_ambient, ltp::lab_set_ambient).noReset();
	addFloat("emissive_factor", "Emissive light amount.", 0.0f, 10.0f, ltp::lab_get_emissive, ltp::lab_set_emissive).noReset();
	addFloat("exposure", "Exposure.", 0.0f, 8.0f, ltp::current_exposure,
		[&lab](float value) { lab.Renderer->setExposureLevel(value); }).noReset();
	addInt("bloom", "Bloom level.", 0, 200, []() { return gr_bloom_intensity(); },
		[&lab](int value) { lab.Renderer->setBloomLevel(value); });
	addEnum("antialiasing", "Antialiasing method.",
		{"None", "FXAA Low", "FXAA Medium", "FXAA High", "SMAA Low", "SMAA Medium", "SMAA High", "SMAA Ultra"},
		[]() { return static_cast<int>(Gr_aa_mode); },
		// Not setAAMode(), because it also shows the motion debris
		[](int value) { Gr_aa_mode = static_cast<AntiAliasMode>(value); });

	SCP_vector<SCP_string> tonemappers;
	for (const auto algorithm : Tonemappers) {
		tonemappers.push_back(ltp::tonemapper_to_name(algorithm));
	}
	addEnum("tonemapper", "Tonemapper. Not available with HDR output.", tonemappers,
		[]() {
			const auto it = std::find(Tonemappers.begin(), Tonemappers.end(), ltp::current_tonemapper());
			return static_cast<int>(std::distance(Tonemappers.begin(), it));
		},
		[](int index) { LabRenderer::setTonemapper(Tonemappers[index]); })
		.availableIf([]() { return !Gr_hdr_output_active; }).noReset();

	using ppc = ltp::piecewise_power_curve_values;
	const auto add_curve = [this](const char* name, const char* description, float max, float ppc::*member) {
		addFloat(name, description, 0.0f, max, [member]() { return ltp::lab_get_ppc().*member; },
			[member](float value) {
				auto values = ltp::lab_get_ppc();
				values.*member = value;
				LabRenderer::setPPCValues(values);
			}).noReset();
	};
	add_curve("ppc_toe_strength", "Piecewise power curve: toe strength.", 1.0f, &ppc::toe_strength);
	add_curve("ppc_toe_length", "Piecewise power curve: toe length.", 1.0f, &ppc::toe_length);
	add_curve("ppc_shoulder_angle", "Piecewise power curve: shoulder angle.", 1.0f, &ppc::shoulder_angle);
	add_curve("ppc_shoulder_length", "Piecewise power curve: shoulder length.", 10.0f, &ppc::shoulder_length);
	add_curve("ppc_shoulder_strength", "Piecewise power curve: shoulder strength.", 1.0f, &ppc::shoulder_strength);
}

void LabAgentSettings::addShadowSettings()
{
	addEnum("shadow_method", "Shadow method. Needs a renderer with raytracing.", {"Shadow Maps", "Raytraced"},
		[]() { return static_cast<int>(Shadow_render_method); },
		[](int value) { LabRenderer::setShadowRenderMethod(static_cast<ShadowRenderMethod>(value)); })
		.availableIf(shadows_raytracing_supported);
	addEnum("rt_shadow_quality", "Low: only directional lights have raytraced shadows. High: local lights also.", {"Low", "High"},
		[]() { return static_cast<int>(Rt_shadow_quality); },
		[](int value) { LabRenderer::setRtShadowQuality(static_cast<RTShadowQuality>(value)); })
		.availableIf(shadows_raytracing_supported);
	addInt("rt_shadow_lights", "Maximum number of directional lights with raytraced shadows.", 1, 8,
		[]() { return Max_rt_shadow_lights; }, LabRenderer::setMaxRtShadowLights)
		.availableIf(shadows_raytracing_supported);
	addInt("rt_shadow_local_lights", "Maximum number of local lights with raytraced shadows.", 0, 64,
		[]() { return Max_rt_shadow_local_lights; }, LabRenderer::setMaxRtShadowLocalLights)
		.availableIf(shadows_raytracing_supported);
	addFloat("rt_shadow_bias_min", "Minimum bias of raytraced shadows.", 0.0f, 4.0f,
		[]() { return Rt_shadow_bias_min; }, LabRenderer::setRtShadowBiasMin)
		.availableIf(shadows_raytracing_supported);
	addFloat("rt_shadow_bias_max", "Maximum bias of raytraced shadows.", 0.5f, 16.0f,
		[]() { return Rt_shadow_bias_max; }, LabRenderer::setRtShadowBiasMax)
		.availableIf(shadows_raytracing_supported);
	addInt("rt_shadow_samples", "Samples for each raytraced shadow.", 1, 16,
		[]() { return shadows_rt_sample_count(); }, LabRenderer::setRtShadowSamples)
		.availableIf(shadows_raytracing_supported);
	addBool("shadow_contact_hardening", "Make shadow maps softer far from the object.",
		[]() { return Shadow_contact_hardening_enabled; }, LabRenderer::setShadowContactHardening)
		.availableIf(shadow_contact_hardening_supported);
	addFloat("sun_angular_size", "Size of all suns in degrees. -1 uses the table values. Needs a mission background.", -1.0f, 10.0f,
		[]() { return Sun_angular_size_override; },
		[](float value) { LabRenderer::setSunAngularSizeOverride(value < 0.0f ? SUN_ANGULAR_SIZE_UNSPECIFIED : value); });
}

void LabAgentSettings::addSsaoSettings()
{
	addEnum("ssao", "Screen-space ambient occlusion samples.", {"Off", "4", "8", "16"},
		[]() {
			int index = 0;
			for (size_t i = 0; i < Ssao_sample_counts.size(); ++i) {
				if (Ssao_samples >= Ssao_sample_counts[i]) {
					index = sz2i(i);
				}
			}
			return index;
		},
		[](int index) { LabRenderer::setSsaoSamples(Ssao_sample_counts[index]); })
		.availableIf(ssao_supported);
	addFloat("ssao_screen_radius", "SSAO screen radius.", 0.01f, 0.5f,
		ltp::current_ssao_screen_radius, ltp::lab_set_ssao_screen_radius).availableIf(ssao_supported).noReset();
	addFloat("ssao_max_radius", "SSAO maximum radius.", 1.0f, 1.0e6f,
		ltp::current_ssao_max_radius, ltp::lab_set_ssao_max_radius).availableIf(ssao_supported).noReset();
	addFloat("ssao_intensity", "SSAO intensity.", 0.05f, 4.0f,
		ltp::current_ssao_intensity, ltp::lab_set_ssao_intensity).availableIf(ssao_supported).noReset();
	addEnum("ssao_filter", "SSAO filter.", {"Auto", "Off", "5 taps", "13 taps"},
		[]() { return static_cast<int>(Ssao_settings.filter); },
		[](int value) {
			auto settings = Ssao_settings;
			settings.filter = static_cast<SsaoFilterMode>(value);
			LabRenderer::setSsaoSettings(settings);
		}).availableIf(ssao_supported);
	addEnum("ssao_noise", "SSAO noise.", {"Auto", "Constant", "Animated"},
		[]() { return static_cast<int>(Ssao_settings.noise); },
		[](int value) {
			auto settings = Ssao_settings;
			settings.noise = static_cast<SsaoNoiseMode>(value);
			LabRenderer::setSsaoSettings(settings);
		}).availableIf(ssao_supported);
	addBool("ssao_bent_normals", "Use SSAO bent normals. Needs an environment map.",
		[]() { return Ssao_settings.bent_normals; },
		[](bool value) {
			auto settings = Ssao_settings;
			settings.bent_normals = value;
			LabRenderer::setSsaoSettings(settings);
		}).availableIf(ssao_supported);
	addBool("ssao_debug_view", "Show only SSAO. Set emissive_factor to 0 also.",
		[]() { return Ssao_settings.debug_view; },
		[](bool value) {
			auto settings = Ssao_settings;
			settings.debug_view = value;
			LabRenderer::setSsaoSettings(settings);
		}).availableIf(ssao_supported);
}

void LabAgentSettings::addVolumetricSettings()
{
	const auto available = []() { return The_mission.volumetrics.has_value(); };

	const auto add_bool = [&](const char* name, const char* description, bool volumetric_nebula::*member) {
		addBool(name, description, [member]() { return (*The_mission.volumetrics).*member; },
			[member](bool value) { (*The_mission.volumetrics).*member = value; }).availableIf(available).noReset();
	};
	const auto add_int = [&](const char* name, const char* description, int min, int max, int volumetric_nebula::*member) {
		addInt(name, description, min, max, [member]() { return (*The_mission.volumetrics).*member; },
			[member](int value) { (*The_mission.volumetrics).*member = value; }).availableIf(available).noReset();
	};
	const auto add_float = [&](const char* name, const char* description, float min, float max, float volumetric_nebula::*member) {
		addFloat(name, description, min, max, [member]() { return (*The_mission.volumetrics).*member; },
			[member](float value) { (*The_mission.volumetrics).*member = value; }).availableIf(available).noReset();
	};

	add_bool("volumetric_edge_smoothing", "Volumetric nebula: smooth the edges. Needs a background with a volumetric nebula.", &volumetric_nebula::doEdgeSmoothing);
	add_int("volumetric_steps", "Volumetric nebula: steps until opaque.", 2, 30, &volumetric_nebula::steps);
	add_int("volumetric_light_steps", "Volumetric nebula: steps towards the sun.", 2, 10, &volumetric_nebula::globalLightSteps);
	add_float("volumetric_max_opacity", "Volumetric nebula: maximum opacity.", 0.0001f, 1.0f, &volumetric_nebula::alphaLim);
	add_float("volumetric_opacity_distance", "Volumetric nebula: opacity distance.", 0.1f, 100.0f, &volumetric_nebula::opacityDistance);
	add_float("volumetric_emissive_spread", "Volumetric nebula: emissive light spread.", 0.1f, 2.0f, &volumetric_nebula::emissiveSpread);
	add_float("volumetric_emissive_intensity", "Volumetric nebula: emissive light intensity.", 0.0f, 2.0f, &volumetric_nebula::emissiveIntensity);
	add_float("volumetric_emissive_falloff", "Volumetric nebula: emissive light falloff.", 0.1f, 2.0f, &volumetric_nebula::emissiveFalloff);
	add_float("volumetric_henyey_greenstein", "Volumetric nebula: Henyey-Greenstein coefficient.", -1.0f, 1.0f, &volumetric_nebula::henyeyGreensteinCoeff);
	add_float("volumetric_sun_falloff", "Volumetric nebula: sun falloff factor.", 0.1f, 3.0f, &volumetric_nebula::globalLightDistanceFactor);
	add_bool("volumetric_noise", "Volumetric nebula: use noise.", &volumetric_nebula::noiseActive);
	add_float("volumetric_noise_intensity", "Volumetric nebula: noise intensity.", 0.0f, 3.0f, &volumetric_nebula::noiseColorIntensity);
}
