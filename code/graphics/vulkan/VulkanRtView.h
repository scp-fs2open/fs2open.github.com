#pragma once

#include "VulkanRaytracingScene.h"

#include "globalincs/pstypes.h"
#include "graphics/grinternal.h"
#include "lighting/lighting.h"

#include <vulkan/vulkan.hpp>

// The current view and its lights, in the form that the ray tracing shaders use. The path tracer, the denoiser and the
// debug views use these functions.

namespace graphics::vulkan {

/**
 * @brief The camera of the current view for ray tracing
 *
 * The ray direction of a pixel is forward + ndc.x * right + ndc.y * up. The origin is relative to the TLAS origin.
 */
struct RtCamera {
	vec4 origin;
	vec4 forward;
	vec4 right;
	vec4 up;
	vec4 viewport; // x, y, width, height
};
RtCamera getRtCamera(const vk::Viewport& viewport);

// The view of the surfaces in the G-buffer. The cockpit pass sets the matrices of the main scene again before its lights.
const matrix4& getRtViewMatrix();
matrix getRtViewOrientation();

// The main scene and the cockpit of each eye are separate views, because each has its own camera and history
constexpr uint32_t PATH_TRACING_VIEWS = 2 * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES);
uint32_t getPathTracingView();

// The cone angle of a pixel in radians. Includes the texture bias of the upscaler.
float getRtPixelAngle(const vk::Viewport& viewport);

// The objects that the camera of the current view can see
uint32_t getCameraRayCullMask();

// Sets w to 0
vec4 toVec4(const vec3d& v);

// Copies data for a shader storage buffer to a buffer of the current frame. Creates the buffer if necessary. Without data,
// the buffer contains zeros, because a descriptor must be valid.
vk::DescriptorBufferInfo uploadStorageData(gr_buffer_handle& buffer, const void* data, size_t bytes);

// Copies the lights to a buffer of the current frame. Creates the buffer if necessary. It contains at least one light.
vk::DescriptorBufferInfo uploadRtLights(gr_buffer_handle& buffer, const SCP_vector<RtLight>& lights);

} // namespace graphics::vulkan
