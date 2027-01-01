
#include "matrix.h"

#include "graphics/openxr.h"
#include "graphics/util/UniformBuffer.h"
#include "cmdline/cmdline.h"

#include <graphics/util/uniform_structs.h>

transform_stack gr_model_matrix_stack;
matrix4 gr_view_matrix;
matrix4 gr_model_view_matrix;
matrix4 gr_projection_matrix;
matrix4 gr_last_projection_matrix;
matrix4 gr_last_view_matrix;

matrix4 gr_texture_matrix;

matrix4 gr_env_texture_matrix;

float gr_near_plane;

bool gr_htl_projection_matrix_set = false;

static int modelview_matrix_depth = 1;
static bool htl_view_matrix_set   = false;
static int htl_2d_matrix_depth    = 0;
static bool htl_2d_matrix_set     = false;

static bool matrix_uniform_up_to_date = false;

static bool  gr_ortho_override_active   = false;
static float gr_ortho_override_distance = 0.0f;

bool Gr_motion_vectors_active = false;

namespace {
struct velocity_camera {
	matrix4 view_proj;
	matrix4 previous_view_proj;

	void capture()
	{
		previous_view_proj = view_proj;
		vm_matrix4_x_matrix4(&view_proj, &gr_projection_matrix, &gr_view_matrix);
	}
};

// The scene camera without its position. A matrix with a position far from the origin loses the precision that a
// reprojection of the background needs.
struct relative_camera {
	matrix4 rotation_proj;
	matrix4 previous_rotation_proj;
	vec3d position = vmd_zero_vector;
	vec3d previous_position = vmd_zero_vector;

	void capture(const vec3d& view_position)
	{
		previous_rotation_proj = rotation_proj;
		previous_position = position;

		matrix4 rotation = gr_view_matrix;
		rotation.a1d[12] = rotation.a1d[13] = rotation.a1d[14] = 0.0f;
		vm_matrix4_x_matrix4(&rotation_proj, &gr_projection_matrix, &rotation);
		position = view_position;
	}

	// Transforms a world offset to the current camera to clip coordinates of the previous camera, for a point that did not
	// move in the world
	matrix4 offset_to_previous_clip() const
	{
		const vec3d movement = position - previous_position;
		matrix4 translation, result;
		vm_matrix4_set_transform(&translation, &vmd_identity_matrix, &movement);
		vm_matrix4_x_matrix4(&result, &previous_rotation_proj, &translation);
		return result;
	}
};

struct temporal_view {
	velocity_camera scene;
	relative_camera scene_relative;
	velocity_camera cockpit;
	matrix4 cockpit_last_view_proj;
	vec3d cockpit_sway = vmd_zero_vector;
	vec3d cockpit_last_sway = vmd_zero_vector;
	bool reset_requested = true;
	uint32_t scene_count = 0;
};

// In VR, each eye's previous frame is its own, not the other eye's
std::array<temporal_view, 2> Temporal_views;

temporal_view& current_temporal_view()
{
	return Temporal_views[openxr_get_current_eye()];
}
}

static uint32_t Temporal_reset_count = 0;
static const velocity_camera* Current_velocity_camera = &Temporal_views[0].scene;
static float Scene_viewport_rect[4] = {0.0f, 0.0f, 1.0f, 1.0f};

uint32_t gr_get_temporal_reset_count()
{
	return Temporal_reset_count;
}

uint32_t gr_get_scene_camera_count()
{
	return current_temporal_view().scene_count;
}

void gr_reset_temporal_history()
{
	++Temporal_reset_count;
	for (auto& view : Temporal_views) {
		view.reset_requested = true;
	}
}

bool gr_consume_temporal_reset()
{
	auto& view = current_temporal_view();
	const bool requested = view.reset_requested;
	view.reset_requested = false;
	return requested;
}

void gr_capture_scene_camera(const vec3d& view_position)
{
	auto& view = current_temporal_view();
	++view.scene_count;
	view.scene.capture();
	view.scene_relative.capture(view_position);
	view.cockpit_last_view_proj = view.cockpit.view_proj;
	view.cockpit_last_sway = view.cockpit_sway;
	Current_velocity_camera = &view.scene;

	Scene_viewport_rect[0] = i2fl(gr_screen.offset_x) / i2fl(gr_screen.max_w);
	Scene_viewport_rect[1] = i2fl(gr_screen.offset_y) / i2fl(gr_screen.max_h);
	Scene_viewport_rect[2] = i2fl(gr_screen.clip_width) / i2fl(gr_screen.max_w);
	Scene_viewport_rect[3] = i2fl(gr_screen.clip_height) / i2fl(gr_screen.max_h);
}

void gr_begin_cockpit_camera(const matrix* ship_orient, const matrix* ship_last_orient, const vec3d* sway)
{
	auto& view = current_temporal_view();
	vm_matrix4_x_matrix4(&view.cockpit.view_proj, &gr_projection_matrix, &gr_view_matrix);
	view.cockpit_sway = *sway;

	// Everything drawn here hangs off the ship's rotation plus the sway offset, so last frame's position of a point is
	// its current one moved by the change of that frame.
	matrix current = *ship_orient;
	matrix last = *ship_last_orient;
	matrix4 current_frame, inverse_current, last_frame, frame_change;
	vm_matrix4_set_transform(&current_frame, &current, &view.cockpit_sway);
	vm_matrix4_set_transform(&last_frame, &last, &view.cockpit_last_sway);
	vm_inverse_matrix4(&inverse_current, &current_frame);
	vm_matrix4_x_matrix4(&frame_change, &last_frame, &inverse_current);
	vm_matrix4_x_matrix4(&view.cockpit.previous_view_proj, &view.cockpit_last_view_proj, &frame_change);

	Current_velocity_camera = &view.cockpit;
}

void gr_end_cockpit_camera()
{
	Current_velocity_camera = &current_temporal_view().scene;
}

bool gr_get_view_reprojection(const matrix4& view, matrix4* reprojection, float viewport_rect[4])
{
	const auto& cameras = current_temporal_view();
	memcpy(viewport_rect, Scene_viewport_rect, sizeof(Scene_viewport_rect));

	matrix4 previous, to_offset = view;
	if (Current_velocity_camera == &cameras.cockpit) {
		// The cockpit is always near the origin, so its matrices are exact
		previous = cameras.cockpit.previous_view_proj;
	} else {
		previous = cameras.scene_relative.offset_to_previous_clip();
		to_offset.a1d[12] = to_offset.a1d[13] = to_offset.a1d[14] = 0.0f;
	}

	matrix4 inverse_view;
	if (!vm_inverse_matrix4(&inverse_view, &to_offset)) {
		vm_matrix4_set_identity(reprojection);
		return false;
	}
	vm_matrix4_x_matrix4(reprojection, &previous, &inverse_view);
	return true;
}

void gr_get_scene_reprojection(matrix4* reprojection, float viewport_rect[4])
{
	const auto& camera = current_temporal_view().scene_relative;
	memcpy(viewport_rect, Scene_viewport_rect, sizeof(Scene_viewport_rect));

	// Not invertible until a scene has captured a camera
	matrix4 inverse_current;
	if (!vm_inverse_matrix4(&inverse_current, &camera.rotation_proj)) {
		vm_matrix4_set_identity(reprojection);
		return;
	}

	const matrix4 previous = camera.offset_to_previous_clip();
	vm_matrix4_x_matrix4(reprojection, &previous, &inverse_current);
}

void gr_get_velocity_uniforms(graphics::velocity_camera_data* out)
{
	// Only shaders writing motion vectors read this, and those only run in a scene that has them
	if (!Gr_motion_vectors_active) {
		return;
	}
	out->viewProj = Current_velocity_camera->view_proj;
	out->prevViewProj = Current_velocity_camera->previous_view_proj;
	out->uvScale[0] = Scene_viewport_rect[2];
	out->uvScale[1] = Scene_viewport_rect[3];
}

static matrix4 create_view_matrix(const vec3d* pos, const matrix* orient)
{
	vec3d scaled_pos;
	vec3d inv_pos;
	matrix scaled_orient = *orient;
	matrix inv_orient;

	vm_vec_copy_scale(&scaled_pos, pos, -1.0f);
	vm_vec_scale(&scaled_orient.vec.fvec, -1.0f);

	vm_copy_transpose(&inv_orient, &scaled_orient);
	vm_vec_rotate(&inv_pos, &scaled_pos, &scaled_orient);

	matrix4 out;
	vm_matrix4_set_transform(&out, &inv_orient, &inv_pos);

	return out;
}
static void create_perspective_projection_matrix(matrix4 *out, float left, float right, float bottom, float top, float near_dist, float far_dist)
{
	memset(out, 0, sizeof(matrix4));

	out->a1d[0] = 2.0f * near_dist / (right - left);
	out->a1d[5] = 2.0f * near_dist / (top - bottom);
	out->a1d[8] = (right + left) / (right - left);
	out->a1d[9] = (top + bottom) / (top - bottom);
	out->a1d[11] = -1.0f;

	if (gr_screen.mode == GraphicsAPI::Vulkan) {
		// Vulkan NDC Z range is [0, 1] (OpenGL is [-1, 1])
		// Y-flip is handled by negative viewport height (VK_KHR_maintenance1)
		out->a1d[10] = -far_dist / (far_dist - near_dist);
		out->a1d[14] = -far_dist * near_dist / (far_dist - near_dist);
	} else {
		// OpenGL NDC Z range is [-1, 1]
		out->a1d[10] = -(far_dist + near_dist) / (far_dist - near_dist);
		out->a1d[14] = -2.0f * far_dist * near_dist / (far_dist - near_dist);
	}
}

static void create_orthographic_projection_matrix(matrix4* out, float left, float right, float bottom, float top, float near_dist, float far_dist)
{
	memset(out, 0, sizeof(matrix4));

	out->a1d[0] = 2.0f / (right - left);
	out->a1d[5] = 2.0f / (top - bottom);
	out->a1d[12] = -(right + left) / (right - left);
	out->a1d[13] = -(top + bottom) / (top - bottom);
	out->a1d[15] = 1.0f;

	if (gr_screen.mode == GraphicsAPI::Vulkan) {
		// Vulkan NDC Z range is [0, 1] (OpenGL is [-1, 1])
		// Y-flip is handled by negative viewport height (VK_KHR_maintenance1)
		out->a1d[10] = -1.0f / (far_dist - near_dist);
		out->a1d[14] = -near_dist / (far_dist - near_dist);
	} else {
		// OpenGL NDC Z range is [-1, 1]
		out->a1d[10] = -2.0f / (far_dist - near_dist);
		out->a1d[14] = -(far_dist + near_dist) / (far_dist - near_dist);
	}
}

void gr_start_instance_matrix(const vec3d *offset, const matrix *rotation)
{
	Assert( htl_view_matrix_set );

	if (offset == NULL) {
		offset = &vmd_zero_vector;
	}

	if (rotation == NULL) {
		rotation = &vmd_identity_matrix;
	}

	gr_model_matrix_stack.push(offset, rotation);

	const auto& model_matrix = gr_model_matrix_stack.get_transform();
	vm_matrix4_x_matrix4(&gr_model_view_matrix, &gr_view_matrix, &model_matrix);

	modelview_matrix_depth++;

	matrix_uniform_up_to_date = false;
}

void gr_start_angles_instance_matrix(const vec3d *pos, const angles *rotation)
{
	Assert(htl_view_matrix_set);

	matrix m;
	vm_angles_2_matrix(&m, rotation);

	gr_start_instance_matrix(pos, &m);
}

void gr_end_instance_matrix()
{
	Assert(htl_view_matrix_set);

	gr_model_matrix_stack.pop();

	const auto& model_matrix = gr_model_matrix_stack.get_transform();
	vm_matrix4_x_matrix4(&gr_model_view_matrix, &gr_view_matrix, &model_matrix);

	modelview_matrix_depth--;

	matrix_uniform_up_to_date = false;
}

// the projection matrix; fov, aspect ratio, near, far
void gr_set_proj_matrix(fov_t fov, float aspect, float z_near, float z_far) {
	if (gr_screen.rendering_to_texture != -1) {
		gr_set_viewport(gr_screen.offset_x, gr_screen.offset_y, gr_screen.clip_width, gr_screen.clip_height);
	} else {
		gr_set_viewport(gr_screen.offset_x, (gr_screen.max_h - gr_screen.offset_y - gr_screen.clip_height), gr_screen.clip_width, gr_screen.clip_height);
	}

	gr_last_projection_matrix = gr_projection_matrix;

	if (gr_ortho_override_active && std::holds_alternative<float>(fov)) {
		float half_h = gr_ortho_override_distance * tanf(std::get<float>(fov) * 0.5f);
		float half_w = half_h * aspect;
		if (gr_screen.rendering_to_texture != -1) {
			create_orthographic_projection_matrix(&gr_projection_matrix, -half_w, half_w, half_h, -half_h, z_near, z_far);
		} else {
			create_orthographic_projection_matrix(&gr_projection_matrix, -half_w, half_w, -half_h, half_h, z_near, z_far);
		}
		// Clear after the first call so that shadow/deferred
		// restore calls later in the same frame are not affected
		gr_ortho_override_active = false;
	} else if (std::holds_alternative<float>(fov)) {
		float clip_width, clip_height;
		clip_height = tan(std::get<float>(fov) * 0.5f) * z_near;
		clip_width = clip_height * aspect;
		if (gr_screen.rendering_to_texture != -1) {
			create_perspective_projection_matrix(&gr_projection_matrix, -clip_width, clip_width, clip_height, -clip_height, z_near, z_far);
		} else {
			create_perspective_projection_matrix(&gr_projection_matrix, -clip_width, clip_width, -clip_height, clip_height, z_near, z_far);
		}
	}
	else {
		const auto& afov = std::get<asymmetric_fov>(fov);
		float clip_l = tanf(afov.left) * z_near;
		float clip_r = tanf(afov.right) * z_near;
		float clip_u = tanf(afov.up) * z_near;
		float clip_d = tanf(afov.down) * z_near;
		if (gr_screen.rendering_to_texture != -1) {
			create_perspective_projection_matrix(&gr_projection_matrix, clip_l, clip_r, clip_u, clip_d, z_near, z_far);
		}
		else {
			create_perspective_projection_matrix(&gr_projection_matrix, clip_l, clip_r, clip_d, clip_u, z_near, z_far);
		}
	}

	gr_htl_projection_matrix_set = true;

	matrix_uniform_up_to_date = false;
	gr_near_plane = z_near;
}

void gr_end_proj_matrix() {
	gr_set_viewport(0, 0, gr_screen.max_w, gr_screen.max_h);

	gr_last_projection_matrix = gr_projection_matrix;

	// the top and bottom positions are reversed on purpose, but RTT needs them the other way
	if (gr_screen.rendering_to_texture != -1) {
		create_orthographic_projection_matrix(&gr_projection_matrix, 0.0f, i2fl(gr_screen.max_w), 0.0f, i2fl(gr_screen.max_h), -1.0f, 1.0f);
	} else {
		create_orthographic_projection_matrix(&gr_projection_matrix, 0.0f, i2fl(gr_screen.max_w), i2fl(gr_screen.max_h), 0.0f, -1.0f, 1.0f);
	}

	gr_htl_projection_matrix_set = false;

	matrix_uniform_up_to_date = false;
}

void gr_set_view_matrix(const vec3d *pos, const matrix *orient)
{
	Assert(modelview_matrix_depth == 1);

	gr_view_matrix = create_view_matrix(pos, orient);

	gr_model_matrix_stack.clear();
	gr_model_view_matrix = gr_view_matrix;

	if (Cmdline_env) {
		// setup the texture matrix which will make the the envmap keep lined
		// up properly with the environment

		// r.xyz  <--  r.x, u.x, f.x
		gr_env_texture_matrix.a1d[0] = gr_model_view_matrix.a1d[0];
		gr_env_texture_matrix.a1d[1] = gr_model_view_matrix.a1d[4];
		gr_env_texture_matrix.a1d[2] = gr_model_view_matrix.a1d[8];
		// u.xyz  <--  r.y, u.y, f.y
		gr_env_texture_matrix.a1d[4] = gr_model_view_matrix.a1d[1];
		gr_env_texture_matrix.a1d[5] = gr_model_view_matrix.a1d[5];
		gr_env_texture_matrix.a1d[6] = gr_model_view_matrix.a1d[9];
		// f.xyz  <--  r.z, u.z, f.z
		gr_env_texture_matrix.a1d[8] = gr_model_view_matrix.a1d[2];
		gr_env_texture_matrix.a1d[9] = gr_model_view_matrix.a1d[6];
		gr_env_texture_matrix.a1d[10] = gr_model_view_matrix.a1d[10];

		gr_env_texture_matrix.a1d[15] = 1.0f;
	}

	modelview_matrix_depth = 2;
	htl_view_matrix_set = true;

	matrix_uniform_up_to_date = false;
}

void gr_end_view_matrix()
{
	Assert(modelview_matrix_depth == 2);

	gr_model_matrix_stack.clear();
	vm_matrix4_set_identity(&gr_view_matrix);
	vm_matrix4_set_identity(&gr_model_view_matrix);

	modelview_matrix_depth = 1;
	htl_view_matrix_set = false;

	matrix_uniform_up_to_date = false;
}

// set a view and projection matrix for a 2D element
// TODO: this probably needs to accept values
void gr_set_2d_matrix(/*int x, int y, int w, int h*/)
{
	// don't bother with this if we aren't even going to need it
	if (!gr_htl_projection_matrix_set) {
		return;
	}

	Assert( htl_2d_matrix_set == 0 );
	Assert( htl_2d_matrix_depth == 0 );

	// the viewport needs to be the full screen size since glOrtho() is relative to it
	gr_set_viewport(0, 0, gr_screen.max_w, gr_screen.max_h);

	gr_last_projection_matrix = gr_projection_matrix;

	// the top and bottom positions are reversed on purpose, but RTT needs them the other way
	if (gr_screen.rendering_to_texture != -1) {
		create_orthographic_projection_matrix(&gr_projection_matrix, 0, i2fl(gr_screen.max_w), 0, i2fl(gr_screen.max_h), -1, 1);
	} else {
		create_orthographic_projection_matrix(&gr_projection_matrix, 0, i2fl(gr_screen.max_w), i2fl(gr_screen.max_h), 0, -1, 1);
	}

	matrix4 identity_mat;
	vm_matrix4_set_identity(&identity_mat);

	gr_model_matrix_stack.push_and_replace(identity_mat);

	gr_last_view_matrix = gr_view_matrix;
	gr_view_matrix = identity_mat;

	vm_matrix4_x_matrix4(&gr_model_view_matrix, &gr_view_matrix, &identity_mat);

	htl_2d_matrix_set = true;
	htl_2d_matrix_depth++;

	matrix_uniform_up_to_date = false;
}

// ends a previously set 2d view and projection matrix
void gr_end_2d_matrix()
{
	if (!htl_2d_matrix_set)
		return;

	Assert( htl_2d_matrix_depth == 1 );

	// reset viewport to what it was originally set to by the proj matrix
	if (gr_screen.rendering_to_texture != -1) {
		gr_set_viewport(gr_screen.offset_x, gr_screen.offset_y, gr_screen.clip_width, gr_screen.clip_height);
	} else {
		gr_set_viewport(gr_screen.offset_x, (gr_screen.max_h - gr_screen.offset_y - gr_screen.clip_height), gr_screen.clip_width, gr_screen.clip_height);
	}

	gr_projection_matrix = gr_last_projection_matrix;

	gr_model_matrix_stack.pop();

	gr_view_matrix = gr_last_view_matrix;

	const auto& model_matrix = gr_model_matrix_stack.get_transform();
	vm_matrix4_x_matrix4(&gr_model_view_matrix, &gr_view_matrix, &model_matrix);

	htl_2d_matrix_set = false;
	htl_2d_matrix_depth = 0;

	matrix_uniform_up_to_date = false;
}

static bool scale_matrix_set = false;

void gr_push_scale_matrix(const vec3d *scale_factor)
{
	if ( (scale_factor->xyz.x == 1) && (scale_factor->xyz.y == 1) && (scale_factor->xyz.z == 1) )
		return;

	scale_matrix_set = true;

	modelview_matrix_depth++;

	gr_model_matrix_stack.push(NULL, NULL, scale_factor);

	const auto& model_matrix = gr_model_matrix_stack.get_transform();
	vm_matrix4_x_matrix4(&gr_model_view_matrix, &gr_view_matrix, &model_matrix);

	matrix_uniform_up_to_date = false;
}

void gr_pop_scale_matrix()
{
	if (!scale_matrix_set)
		return;

	gr_model_matrix_stack.pop();

	const auto& model_matrix = gr_model_matrix_stack.get_transform();
	vm_matrix4_x_matrix4(&gr_model_view_matrix, &gr_view_matrix, &model_matrix);

	modelview_matrix_depth--;
	scale_matrix_set = false;

	matrix_uniform_up_to_date = false;
}
void gr_setup_viewport() {
	if (Gr_inited) {
		// This may be called by FRED before the gr system is actually initialized so we need to make sure that
		// this function call is actually valid at this point.
		gr_set_viewport(0, 0, gr_screen.max_w, gr_screen.max_h);
	}


	gr_last_projection_matrix = gr_projection_matrix;

	// the top and bottom positions are reversed on purpose, but RTT needs them the other way
	if (gr_screen.rendering_to_texture != -1) {
		create_orthographic_projection_matrix(&gr_projection_matrix, 0, i2fl(gr_screen.max_w), 0, i2fl(gr_screen.max_h), -1, 1);
	} else {
		create_orthographic_projection_matrix(&gr_projection_matrix, 0, i2fl(gr_screen.max_w), i2fl(gr_screen.max_h), 0, -1, 1);
	}

	matrix_uniform_up_to_date = false;
}
void gr_reset_matrices() {
	vm_matrix4_set_identity(&gr_projection_matrix);
	vm_matrix4_set_identity(&gr_last_projection_matrix);

	vm_matrix4_set_identity(&gr_view_matrix);
	vm_matrix4_set_identity(&gr_last_view_matrix);

	vm_matrix4_set_identity(&gr_model_view_matrix);
	gr_model_matrix_stack.clear();

	vm_matrix4_set_identity(&gr_texture_matrix);

	matrix_uniform_up_to_date = false;
}

void gr_set_texture_panning(float u, float v, bool enable)
{
	vm_matrix4_set_identity(&gr_texture_matrix);
	if (enable) {
		gr_texture_matrix.a2d[3][0] = u;
		gr_texture_matrix.a2d[3][1] = v;
	}
}

void gr_matrix_on_frame()
{
	// The old uniform state is now out of date and should not be used anymore
	matrix_uniform_up_to_date = false;
}
void gr_matrix_set_uniforms()
{
	if (matrix_uniform_up_to_date) {
		// No changes since last time, no need to update
		return;
	}

	GR_DEBUG_SCOPE("Updating matrix uniforms");

	auto uniform_buffer = gr_get_uniform_buffer(uniform_block_type::Matrices, 1);
	auto& aligner       = uniform_buffer.aligner();

	auto matrix_data             = aligner.addTypedElement<graphics::matrix_uniforms>();
	matrix_data->modelViewMatrix = gr_model_view_matrix;
	matrix_data->projMatrix      = gr_projection_matrix;

	uniform_buffer.submitData();
	gr_bind_uniform_buffer(uniform_block_type::Matrices, uniform_buffer.getBufferOffset(0),
	                       sizeof(graphics::matrix_uniforms), uniform_buffer.bufferHandle());

	matrix_uniform_up_to_date = true;
}

void gr_activate_ortho_proj_override(float camera_distance)
{
	gr_ortho_override_active   = true;
	gr_ortho_override_distance = camera_distance;
}

void gr_deactivate_ortho_proj_override()
{
	gr_ortho_override_active   = false;
	gr_ortho_override_distance = 0.0f;
}
