#pragma once

// The reference path tracer. It replaces the deferred lights of the main scene, and adds more samples to the image
// while the scene and the camera do not change.
//
// Only the Vulkan backend has it. It needs hardware ray tracing. The F3 lab and -gr_path_trace turn it on.

// Changes the path tracer for a check of its result. The values must match path-tracing-c.sdr.
enum class PathTracingTest {
	None,
	Furnace,     // White surfaces in a white environment. The correct result is white for each surface.
	Direct,      // The raster lights and the raster BRDF without bounces. This also removes the other raster light. The
	             // correct result is the raster image.
	Uniform,     // Uniform directions for the bounces. The correct result is that of None.
	Environment, // Shows the environment map behind the scene
};

struct path_tracing_settings {
	bool enabled = false;
	int bounces = 4; // 0 shows only the direct light
	int samples = 1; // for each pixel and frame
	float ambient = 1.0f; // Multiplies the ambient light of the mission. 0 gives the physical result. Needs a bounce.
	bool environment = true;
	bool glow_maps = true; // The light of glow maps on other surfaces
	PathTracingTest test = PathTracingTest::None;
};

constexpr int PATH_TRACING_MAX_BOUNCES = 64;
constexpr int PATH_TRACING_MAX_SAMPLES = 64;
constexpr float PATH_TRACING_MAX_AMBIENT = 10.0f;

// Session settings. Only the command line and the F3 lab change them.
extern path_tracing_settings Path_tracing_settings;

// The number of samples in the current image. The renderer sets this value.
extern int Path_tracing_sample_count;

// Whether the renderer can run the path tracer. See CAPABILITY_PATH_TRACING.
bool path_tracing_supported();

// Whether the path tracer replaces the deferred lights. It does not support VR.
bool path_tracing_active();
