#include "graphics/path_tracing.h"

#include "graphics/2d.h"
#include "graphics/openxr.h"

path_tracing_settings Path_tracing_settings;
int Path_tracing_sample_count = 0;

bool path_tracing_supported()
{
	return gr_is_capable(gr_capability::CAPABILITY_PATH_TRACING);
}

bool path_tracing_active(PathTracingMode mode)
{
	return Path_tracing_settings.mode == mode && !openxr_enabled() && path_tracing_supported();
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
