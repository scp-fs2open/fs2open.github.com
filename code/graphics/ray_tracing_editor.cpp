#include "graphics/ray_tracing_editor.h"

#include <utility>

static const ray_tracing_editor_frame* Current_frame = nullptr;

ray_tracing_editor_frame::ray_tracing_editor_frame(model_params params_in, bool path_tracing_in)
	: params(std::move(params_in)), path_tracing(path_tracing_in), m_previous(Current_frame)
{
	Current_frame = this;
}

ray_tracing_editor_frame::~ray_tracing_editor_frame()
{
	Current_frame = m_previous;
}

const ray_tracing_editor_frame* ray_tracing_editor_frame::current()
{
	return Current_frame;
}
