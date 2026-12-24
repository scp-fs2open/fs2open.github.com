#pragma once

// Path tracing for the main scene. Only the Vulkan backend has it. It needs hardware ray tracing. The F3 lab,
// -gr_path_trace and -gr_path_trace_direct start it.

enum class PathTracingMode {
	Off,
	Reference,   // Traces complete paths, and adds more samples to the image while the scene does not change
	DirectLight, // Replaces the raster lights in a moving scene. The image has noise, because there is no denoiser.
};

// Changes a mode for a check of its result. The values must match path-tracing-pass.sdr.
enum class PathTracingTest {
	None,
	Furnace,     // White surfaces in a white environment. The correct result is white for each surface.
	Direct,      // The raster lights and the raster BRDF without bounces. This also removes the other raster light. The
	             // correct result is the raster image.
	Uniform,     // Uniform directions for the bounces. The correct result is that of None.
	Environment, // Shows the environment map behind the scene

	// Only for PathTracingMode::DirectLight. The image shows the mean of all frames without the ambient light.
	Accumulate,
	AllLights, // One ray for each light. The correct result is that of Accumulate.
};

struct path_tracing_settings {
	PathTracingMode mode = PathTracingMode::Off;
	int light_rays = 1; // Shadow rays for each pixel in PathTracingMode::DirectLight

	// The next settings are for PathTracingMode::Reference
	int bounces = 4; // 0 shows only the direct light
	int samples = 1; // for each pixel and frame
	float ambient = 1.0f; // Multiplies the ambient light of the mission. 0 gives the physical result. Needs a bounce.
	bool environment = true;
	bool glow_maps = true; // The light of glow maps on other surfaces
	PathTracingTest test = PathTracingTest::None;
};

constexpr int PATH_TRACING_MAX_BOUNCES = 64;
constexpr int PATH_TRACING_MAX_SAMPLES = 64;
constexpr int PATH_TRACING_MAX_LIGHT_RAYS = 16;
constexpr float PATH_TRACING_MAX_AMBIENT = 10.0f;

// Session settings. Only the command line and the F3 lab change them.
extern path_tracing_settings Path_tracing_settings;

// The number of samples in the current image. The renderer sets this value.
extern int Path_tracing_sample_count;

// Whether the renderer can run the path tracer. See CAPABILITY_PATH_TRACING.
bool path_tracing_supported();

// Whether the renderer uses this mode now. No mode supports VR.
bool path_tracing_active(PathTracingMode mode);

// Whether the renderer uses a mode that is not Off
bool path_tracing_active();
