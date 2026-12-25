#include "mission/GraphicsSettings.h"

#include <cmdline/cmdline.h>
#include <mod_table/mod_table.h>
#include <options/OptionsManager.h>

#include <QSettings>

#include <algorithm>
#include <cmath>

namespace fso::fred {

namespace {

const char* SETTINGS_GROUP = "Preferences";

const char* KEY_BACKEND = "view_graphics_backend";
const char* KEY_POST_PROCESSING = "view_enable_post_processing";
const char* KEY_SHADOW_QUALITY = "view_graphics_shadow_quality";
const char* KEY_SHADOW_CONTACT_HARDENING = "view_graphics_shadow_contact_hardening";
const char* KEY_SHADOW_METHOD = "view_graphics_shadow_method";
const char* KEY_AA_MODE = "view_graphics_aa_mode";
const char* KEY_PATH_TRACING = "view_graphics_path_tracing";
const char* KEY_TEXTURE_FILTER = "view_graphics_texture_filter";
const char* KEY_ANISOTROPY = "view_graphics_anisotropy";
const char* KEY_GAMMA = "view_graphics_gamma";

// A settings file can be hand-edited or left over from a build with a different set of values, so
// anything that ends up in an enum or a fixed value list gets checked rather than cast blindly.
template <typename T>
T readEnum(const QSettings& settings, const char* key, T fallback, T highest)
{
	const int raw = settings.value(key, static_cast<int>(fallback)).toInt();

	if (raw < 0 || raw > static_cast<int>(highest)) {
		return fallback;
	}

	return static_cast<T>(raw);
}

bool isAnisotropyLevel(float value)
{
	if (!std::isfinite(value) || value < 1.0f || value > 1024.0f) {
		return false;
	}
	const auto level = static_cast<int>(value);
	return static_cast<float>(level) == value && (level & (level - 1)) == 0;
}

} // namespace

bool GraphicsSettings::operator==(const GraphicsSettings& rhs) const
{
	return backend == rhs.backend && enablePostProcessing == rhs.enablePostProcessing &&
	       shadowQuality == rhs.shadowQuality && shadowQualityChosen == rhs.shadowQualityChosen &&
	       shadowContactHardening == rhs.shadowContactHardening && shadowMethod == rhs.shadowMethod &&
	       aaMode == rhs.aaMode && aaModeChosen == rhs.aaModeChosen && pathTracing == rhs.pathTracing &&
	       pathTracingChosen == rhs.pathTracingChosen && gamma == rhs.gamma &&
	       textureFilter == rhs.textureFilter && anisotropy == rhs.anisotropy;
}

GraphicsSettings GraphicsSettings::load()
{
	GraphicsSettings out;

	QSettings settings;
	settings.beginGroup(SETTINGS_GROUP);

	if (settings.contains(KEY_BACKEND)) {
		// Only OpenGL and, on a build that has it, Vulkan are valid explicit choices. Stub, a Vulkan
		// choice this build can't honour, or a garbage value from a hand-edited file all keep
		// GraphicsAPI::Default, same as an absent key -- see the field comment for why that matters.
		const auto raw = static_cast<GraphicsAPI>(settings.value(KEY_BACKEND).toInt());
		if (raw == GraphicsAPI::OpenGL) {
			out.backend = GraphicsAPI::OpenGL;
		}
#ifdef WITH_VULKAN
		else if (raw == GraphicsAPI::Vulkan) {
			out.backend = GraphicsAPI::Vulkan;
		}
#endif
	}

	out.enablePostProcessing = settings.value(KEY_POST_PROCESSING, out.enablePostProcessing).toBool();
	// Without a saved choice, show the values that the engine uses now: before gr_init(), the values that
	// parse_cmdline() and mod_table_init() set (-enable_shadows, -aa, or the $Shadow Quality Default: of a mod).
	// After gr_init(), Shadow_quality can also be lower, if the GPU cannot do shadows.
	out.shadowQualityChosen = settings.contains(KEY_SHADOW_QUALITY);
	out.shadowQuality = readEnum(settings, KEY_SHADOW_QUALITY, Shadow_quality, ShadowQuality::Ultra);
	out.shadowContactHardening =
		settings.value(KEY_SHADOW_CONTACT_HARDENING, out.shadowContactHardening).toBool();
	out.shadowMethod =
		readEnum(settings, KEY_SHADOW_METHOD, out.shadowMethod, ShadowRenderMethod::Raytraced);
	out.aaModeChosen = settings.contains(KEY_AA_MODE);
	out.aaMode = readEnum(settings, KEY_AA_MODE, Gr_aa_mode, AntiAliasMode::SMAA_Ultra);

	// Any other value means "no choice"
	const auto pathTracing = readEnum(settings, KEY_PATH_TRACING, PathTracingMode::Reference, PathTracingMode::GlobalIllumination);
	out.pathTracingChosen = pathTracing != PathTracingMode::Reference;
	out.pathTracing = out.pathTracingChosen ? pathTracing : Path_tracing_settings.mode;

	// A hand-edited value must stay in the range of the dialog's spin box
	if (settings.contains(KEY_GAMMA)) {
		bool ok = false;
		const float gamma = settings.value(KEY_GAMMA).toFloat(&ok);
		if (ok && std::isfinite(gamma)) {
			out.gamma = std::clamp(gamma, MIN_GAMMA, MAX_GAMMA);
		}
	}

	if (settings.contains(KEY_TEXTURE_FILTER)) {
		out.textureFilter = settings.value(KEY_TEXTURE_FILTER).toInt() != 0 ? 1 : 0;
	}

	// Only a power of two of at least 1 is a level. Any other value means "no choice".
	if (settings.contains(KEY_ANISOTROPY)) {
		bool ok = false;
		const float anisotropy = settings.value(KEY_ANISOTROPY).toFloat(&ok);
		if (ok && isAnisotropyLevel(anisotropy)) {
			out.anisotropy = anisotropy;
		}
	}

	settings.endGroup();

	return out;
}

void GraphicsSettings::save() const
{
	QSettings settings;
	settings.beginGroup(SETTINGS_GROUP);

	settings.setValue(KEY_POST_PROCESSING, enablePostProcessing);
	settings.setValue(KEY_SHADOW_CONTACT_HARDENING, shadowContactHardening);
	settings.setValue(KEY_SHADOW_METHOD, static_cast<int>(shadowMethod));
	settings.setValue(KEY_GAMMA, gamma);

	// Don't write the sentinels back out -- an absent key is what keeps the engine default in play.
	// The QSettings file is the same for all mods, so a value that the user did not choose would
	// override the command line and the defaults of each mod from then on.
	if (shadowQualityChosen) {
		settings.setValue(KEY_SHADOW_QUALITY, static_cast<int>(shadowQuality));
	}

	if (aaModeChosen) {
		settings.setValue(KEY_AA_MODE, static_cast<int>(aaMode));
	}

	if (pathTracingChosen) {
		settings.setValue(KEY_PATH_TRACING, static_cast<int>(pathTracing));
	}

	if (backend != GraphicsAPI::Default) {
		settings.setValue(KEY_BACKEND, static_cast<int>(backend));
	}

	if (textureFilter != NO_TEXTURE_FILTER_CHOICE) {
		settings.setValue(KEY_TEXTURE_FILTER, textureFilter);
	}

	if (anisotropy != NO_ANISOTROPY_CHOICE) {
		settings.setValue(KEY_ANISOTROPY, anisotropy);
	}

	settings.endGroup();
}

void GraphicsSettings::applyLive() const
{
	if (aaModeChosen) {
		Gr_aa_mode = aaMode;
	}

	// path_tracing_active() examines the support of the GPU before the renderer uses this
	if (pathTracingChosen) {
		Path_tracing_settings.mode = pathTracing;
	}

	// qtFRED does not load the engine options, so nothing else writes this global. The shadow
	// code reads it on each frame, thus the change applies immediately. If the GPU cannot do
	// contact hardening, shadow_contact_hardening_enabled() ignores this value.
	Shadow_contact_hardening_enabled = shadowContactHardening;
	gr_set_gamma(gamma);

	// Same as Gr_aa_mode: this is what Graphics.ShadowRenderMethod's own .bind_to() does, and it is
	// harmless to set even when raytraced shadows are not actually available this session --
	// shadows_use_raytracing() re-checks shadows_raytracing_supported() before anything reads it.
	Shadow_render_method = shadowMethod;
}

GraphicsSettings GraphicsSettings::applyBeforeGrInit()
{
	const GraphicsSettings settings = load();

	// Commandline always wins (see gr_init()'s own "Commandline ALWAYS wins" comment), so only fill
	// in the backend here if -vulkan/-opengl didn't already set it. If the user has never chosen one
	// in Preferences either, settings.backend is itself GraphicsAPI::Default, and this is a no-op --
	// gr_init() falls through to its own VideocardFs2open/OpenGL fallback exactly as it always has.
	if (Cmdline_graphics_api == GraphicsAPI::Default) {
		Cmdline_graphics_api = settings.backend;
	}

	if (settings.shadowQualityChosen) {
		Shadow_quality = settings.shadowQuality;
	}

	auto* options = options::OptionsManager::instance();

	// Overrides are in-memory only, so they steer this session's gr_init() without touching the
	// config file the game reads its own graphics settings from.
	if (settings.textureFilter != NO_TEXTURE_FILTER_CHOICE) {
		options->setOverride("Graphics.TextureFilter", std::to_string(settings.textureFilter), "qtFRED Preferences");

		// When a mod turns off the in-game options, the engine does not read the override. It
		// reads Gr_texture_filter_override, so set that value also. It is in memory only.
		if (!Using_in_game_options) {
			Gr_texture_filter_override = settings.textureFilter;
		}
	}

	if (settings.anisotropy != NO_ANISOTROPY_CHOICE) {
		options->setOverride("Graphics.Anisotropy", std::to_string(settings.anisotropy), "qtFRED Preferences");

		// When a mod turns off the in-game options, the engine does not read the override. It
		// reads the command-line level, so set that value also. It is in memory only.
		if (!Using_in_game_options) {
			Cmdline_aniso_level = static_cast<int>(settings.anisotropy);
		}
	}

	return settings;
}

} // namespace fso::fred
