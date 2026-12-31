#pragma once

#include "VulkanRaytracingScene.h"

#include "globalincs/pstypes.h"
#include "lighting/lighting.h"

namespace graphics::vulkan {

/**
 * @brief A light for the deferred pass, after the lighting profile, the shadow selection and the light test
 */
struct DeferredLight {
	light source; // Use the members below for the color, the radius and the source radius
	vec3d color = {};
	float radius = 0.0f; // Only for point, tube and cone lights
	float sourceRadius = 0.0f;
	bool shadow = false;
};

struct DeferredLightList {
	// The directional lights, the ambient light, the point and cone lights, and then the tube lights
	SCP_vector<DeferredLight> lights;
	bool environment = true; // Whether the ambient light includes the environment maps
};

// The light that the raster path draws. The path tracer adds the other light.
enum class RasterLight {
	All,
	Ambient, // Only the ambient light, the environment light and SSAO
	None,    // Only the emissive light
};

/**
 * @brief How the light test (-gr_rt_debug 31 to 46) and PathTracingTest::Direct change the raster lights
 *
 * The test compares the light of the path tracer with the raster light. It removes the ambient and environment light.
 */
struct LightTest {
	bool active = false;
	bool shadows = false; // One ray for each light, so the lights have no size
	int onlyType = -1;    // Light_Type, or -1 for all lights
};

/**
 * @brief Get the lights of the current view from the global light list
 * @param shadowsEnabled Whether the lights can have shadows. The global settings then select the lights that have one.
 */
DeferredLightList gatherDeferredLights(bool shadowsEnabled, const LightTest& lightTest);

// The ambient light of the current view. In the cockpit, it has the light modifier of the lighting profile.
vec3d getDeferredAmbientLight();

// Removes the lights that the raster path does not draw
void selectRasterLights(DeferredLightList& list, RasterLight rasterLight);

// The same lights for the ray tracing shaders, without the ambient light. The directional lights come first.
SCP_vector<RtLight> getRtLights(const DeferredLightList& list);

} // namespace graphics::vulkan
