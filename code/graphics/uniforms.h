#pragma once

#include "graphics/util/uniform_structs.h"
#include "material.h"

/**
 * @file
 *
 * @brief Contains procedures for converting rendering data into their GPU uniform representations
 */

namespace graphics {
namespace uniforms {

void convert_model_material(model_uniform_data* data_out,
							const model_material& material,
							const matrix4& model_transform,
							const vec3d& scale,
							size_t transform_buffer_offset,
							const matrix4& prev_model_transform,
							int prev_transform_stride,
							size_t skin_matrix_base,
							int prev_skin_matrix_base = -1);

void convert_shadow_material(shadow_uniform_data* data_out,
							 const matrix4& model_transform,
							 const vec3d& scale,
							 size_t transform_buffer_offset,
							 size_t skin_matrix_base);

}
}
