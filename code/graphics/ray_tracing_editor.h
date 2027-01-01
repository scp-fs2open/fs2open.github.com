#pragma once

#include <functional>

class model_render_params;
class object;

/**
 * @brief One frame of an editor with ray tracing
 *
 * An editor makes this object before gr_scene_texture_begin() or gr_prepare_frame_ray_tracing(), and keeps it until the
 * end of the frame. Other views of the editor, such as a briefing map, do not make this object. Thus they have no path
 * tracing.
 */
class ray_tracing_editor_frame {
  public:
	// Sets how the ray tracing scene shows a ship, a player start or a prop, so that the rays hit the models that the
	// editor draws. Returns false if the editor does not draw the model.
	using model_params = std::function<bool(object*, model_render_params*)>;

	// path_tracing: whether the frame has a deferred pass, which path tracing needs
	ray_tracing_editor_frame(model_params params, bool path_tracing);
	~ray_tracing_editor_frame();

	ray_tracing_editor_frame(const ray_tracing_editor_frame&) = delete;
	ray_tracing_editor_frame& operator=(const ray_tracing_editor_frame&) = delete;

	// The current frame. Null in the game, and for a view of an editor that has no such object.
	static const ray_tracing_editor_frame* current();

	const model_params params;
	const bool path_tracing;

  private:
	// A message box during a frame can start another frame
	const ray_tracing_editor_frame* m_previous;
};
