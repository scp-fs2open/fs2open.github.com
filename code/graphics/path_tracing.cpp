#include "graphics/path_tracing.h"

#include "graphics/2d.h"
#include "graphics/openxr.h"
#include "globalincs/globals.h"
#include "options/Option.h"

path_tracing_settings Path_tracing_settings;
int Path_tracing_sample_count = 0;

static bool Editor_view_supported = false;

// Reference mode is not in the list, because it is a tool for checks and needs a scene that does not change.
// coverity[GLOBAL_INIT_ORDER] -- safe; OptionBuilder::finish() uses Meyers singleton
static auto PathTracingOption = options::OptionBuilder<PathTracingMode>("Graphics.PathTracing",
	std::pair<const char*, int>{"Path Tracing", -1},
	std::pair<const char*, int>{"Traces the light of the scene and the cockpit with hardware raytracing. This needs a fast graphics "
		"card.", -1})
	.enumerator([]() -> SCP_vector<PathTracingMode> {
		if (path_tracing_supported()) {
			return {PathTracingMode::Off, PathTracingMode::DirectLight, PathTracingMode::GlobalIllumination};
		}
		return {PathTracingMode::Off};
	})
	.display(options::MapValueDisplay<PathTracingMode>({
		{PathTracingMode::Off, {"Off", -1}},
		{PathTracingMode::DirectLight, {"Direct Light", -1}},
		{PathTracingMode::GlobalIllumination, {"Global Illumination", -1}},
		{PathTracingMode::Reference, {"Reference", -1}}, // only from -gr_path_trace
	}))
	.bind_to(&Path_tracing_settings.mode)
	.flags({options::OptionFlags::ForceMultiValueSelection})
	.level(options::ExpertLevel::Advanced)
	.category(std::make_pair("Graphics", 1825))
	.default_val(PathTracingMode::Off)
	.importance(78)
	.finish();

void path_tracing_remove_unsupported_options()
{
	if (!path_tracing_supported()) {
		options::OptionsManager::instance()->removeOption(PathTracingOption);
	}
}

bool path_tracing_supported()
{
	return gr_is_capable(gr_capability::CAPABILITY_PATH_TRACING);
}

void path_tracing_set_editor_view_supported(bool supported)
{
	Editor_view_supported = supported;
}

bool path_tracing_active(PathTracingMode mode)
{
	if (Path_tracing_settings.mode != mode || (Fred_running && !Editor_view_supported) || !path_tracing_supported()) {
		return false;
	}
	// The reference and the tests add the samples of many frames, but the head always moves
	return !openxr_enabled() ||
		(mode != PathTracingMode::Reference && Path_tracing_settings.test == PathTracingTest::None);
}

bool path_tracing_active()
{
	return Path_tracing_settings.mode != PathTracingMode::Off && path_tracing_active(Path_tracing_settings.mode);
}

bool path_tracing_denoiser_active()
{
	const auto& settings = Path_tracing_settings;
	return settings.denoise && settings.test == PathTracingTest::None &&
		(path_tracing_active(PathTracingMode::DirectLight) || path_tracing_active(PathTracingMode::GlobalIllumination));
}
