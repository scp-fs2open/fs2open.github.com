#include "VulkanRtView.h"

#include "VulkanBuffer.h"
#include "VulkanRaytracing.h"
#include "VulkanState.h"
#include "gr_vulkan.h"

#include "graphics/matrix.h"
#include "graphics/openxr.h"
#include "graphics/shadows.h"
#include "render/3d.h"

namespace graphics::vulkan {

vec4 toVec4(const vec3d& v)
{
	vec4 out;
	out.xyzw.x = v.xyz.x;
	out.xyzw.y = v.xyz.y;
	out.xyzw.z = v.xyz.z;
	out.xyzw.w = 0.0f;
	return out;
}

uint32_t getPathTracingView()
{
	return (static_cast<uint32_t>(openxr_get_current_eye()) * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES)) +
		static_cast<uint32_t>(Lighting_mode);
}

const matrix4& getRtViewMatrix()
{
	return Lighting_mode == lighting_mode::COCKPIT ? Shadow_view_matrix_render : gr_view_matrix;
}

matrix getRtViewOrientation()
{
	if (Lighting_mode != lighting_mode::COCKPIT) {
		return Eye_matrix;
	}
	// The rows of the matrix are the axes of the view, which looks along -z
	const auto& view = getRtViewMatrix().a1d;
	matrix orient;
	orient.vec.rvec = vm_vec_new(view[0], view[4], view[8]);
	orient.vec.uvec = vm_vec_new(view[1], view[5], view[9]);
	orient.vec.fvec = vm_vec_new(-view[2], -view[6], -view[10]);
	return orient;
}

RtCamera getRtCamera(const vk::Viewport& viewport)
{
	// The view space looks along -z. Elements 8 and 9 are not zero for an asymmetric (VR) frustum.
	const auto& proj = gr_projection_matrix.a1d;
	const matrix orient = getRtViewOrientation();
	vec3d forward, right, up;
	vm_vec_copy_scale(&right, &orient.vec.rvec, 1.0f / proj[0]);
	vm_vec_copy_scale(&up, &orient.vec.uvec, 1.0f / proj[5]);
	forward = orient.vec.fvec;
	vm_vec_scale_add2(&forward, &right, proj[8]);
	vm_vec_scale_add2(&forward, &up, proj[9]);

	RtCamera camera;
	camera.origin = toVec4(shadow_ray_params_deferred().view_origin);
	camera.forward = toVec4(forward);
	camera.right = toVec4(right);
	camera.up = toVec4(up);
	camera.viewport.xyzw = {viewport.x, viewport.y, viewport.width, viewport.height};
	return camera;
}

float getRtPixelAngle(const vk::Viewport& viewport)
{
	// The raster path uses sharper textures if the upscaler is active
	const float lodScale = std::exp2(getStateTracker()->getMaterialLodBias());
	return 2.0f * lodScale / std::abs(gr_projection_matrix.a1d[5] * viewport.height);
}

uint32_t getCameraRayCullMask()
{
	if (Lighting_mode == lighting_mode::COCKPIT) {
		return shadow_ray_params_deferred().cull_mask;
	}
	// ship_render() draws the ship of the viewer only in this mode
	return CAMERA_RAY_CULL_MASK | ((Viewer_mode & VM_TOPDOWN) != 0 ? TLAS_MASK_VIEWER_HULL : 0u);
}

vk::DescriptorBufferInfo uploadStorageData(gr_buffer_handle& buffer, const void* data, size_t bytes)
{
	const std::array<uint32_t, 4> none = {};
	if (bytes == 0) {
		data = none.data();
		bytes = sizeof(none);
	}

	auto* bufferMgr = getBufferManager();
	if (!buffer.isValid()) {
		buffer = bufferMgr->createBuffer(BufferType::Uniform, BufferUsageHint::Dynamic);
	}
	bufferMgr->updateBufferData(buffer, bytes, data);
	return {bufferMgr->getVkBuffer(buffer), bufferMgr->getFrameBaseOffset(buffer), bytes};
}

vk::DescriptorBufferInfo uploadRtLights(gr_buffer_handle& buffer, const SCP_vector<RtLight>& lights)
{
	const RtLight none;
	return lights.empty() ? uploadStorageData(buffer, &none, sizeof(none))
						  : uploadStorageData(buffer, lights.data(), lights.size() * sizeof(RtLight));
}

} // namespace graphics::vulkan
