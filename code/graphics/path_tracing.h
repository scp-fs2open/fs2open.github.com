#pragma once

// Path tracing for the main scene and the cockpit. Only the Vulkan backend has it. It needs hardware ray tracing. The Graphics.PathTracing
// option, the F3 lab, -gr_path_trace, -gr_path_trace_direct and -gr_path_trace_gi start it.

enum class PathTracingMode {
	Off,
	Reference,   // Traces complete paths, and adds more samples to the image while the scene does not change. Not for the
	             // cockpit.
	DirectLight, // Replaces the raster lights in a moving scene
	GlobalIllumination, // As DirectLight, and also replaces the ambient light, the environment light and SSAO
};

// Changes a mode for a check of its result. The values must match path-tracing-pass.sdr.
enum class PathTracingTest {
	None,
	Furnace,     // White surfaces in a white environment. The correct result is white for each surface.
	Direct,      // The raster lights and the raster BRDF without bounces. This also removes the other raster light. The
	             // correct result is the raster image.
	Uniform,     // Uniform directions for the bounces. The correct result is that of None.
	Environment, // Shows the environment map behind the scene

	// Only for DirectLight and GlobalIllumination. The image shows the mean of all frames without the raster light.
	Accumulate,
	AllLights, // One ray for each light. The correct result is that of Accumulate.
};

struct path_tracing_settings {
	PathTracingMode mode = PathTracingMode::Off;
	int light_rays = 1; // Paths for each pixel in DirectLight and GlobalIllumination
	int gi_bounces = 1; // for GlobalIllumination
	bool denoise = true; // for DirectLight and GlobalIllumination

	// The next two settings are for PathTracingMode::Reference
	int bounces = 4; // 0 shows only the direct light
	int samples = 1; // for each pixel and frame

	// The next settings are for Reference and GlobalIllumination
	float ambient = 1.0f; // Multiplies the ambient light of the mission. 0 gives the physical result. Needs a bounce.
	bool environment = true;
	bool glow_maps = true; // The light of glow maps on other surfaces
	PathTracingTest test = PathTracingTest::None;
};

constexpr int PATH_TRACING_MAX_BOUNCES = 64;
constexpr int PATH_TRACING_MAX_GI_BOUNCES = 8;
constexpr int PATH_TRACING_MAX_SAMPLES = 64;
constexpr int PATH_TRACING_MAX_LIGHT_RAYS = 16;
constexpr float PATH_TRACING_MAX_AMBIENT = 10.0f;

// The Graphics.PathTracing option sets the mode. The command line sets all settings for the session. The F3
// lab restores the settings when it closes.
extern path_tracing_settings Path_tracing_settings;

// The number of samples in the current image. The renderer sets this value.
extern int Path_tracing_sample_count;

// Whether the renderer can run the path tracer. See CAPABILITY_PATH_TRACING.
bool path_tracing_supported();

// Removes the option if the renderer cannot run the path tracer
void path_tracing_remove_unsupported_options();

// Whether the current view of an editor has a deferred pass, which path tracing needs. Set this to true before
// gr_scene_texture_begin(), and to false after the frame. An editor without this call has no path tracing.
void path_tracing_set_editor_view_supported(bool supported);

// Whether the renderer uses the mode of the settings now. This is false for Off. VR has no reference mode and no tests.
bool path_tracing_active();

// Whether the current mode uses the denoiser. The denoiser needs motion vectors.
bool path_tracing_denoiser_active();

// Whether the paths collect the light of the environment map. The path tracer then gets the light of the suns from the
// light list, so the map must not contain them.
bool path_tracing_replaces_environment_light();
