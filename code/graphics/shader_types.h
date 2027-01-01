#pragma once

#include "globalincs/pstypes.h"
#include "graphics/2d.h"

// Shared vertex attribute locations.
// Both backends (OpenGL and Vulkan) use these same location numbers
// for vertex shader inputs.
enum VertexAttributeLocation : uint32_t {
	VATTRIB_POSITION     = 0,   // vec2, vec3, or vec4
	VATTRIB_COLOR        = 1,   // vec3/vec4 (normalized u8 or float)
	VATTRIB_TEXCOORD     = 2,   // vec2 or vec4
	VATTRIB_NORMAL       = 3,   // vec3
	VATTRIB_TANGENT      = 4,   // vec4
	VATTRIB_MODELID      = 5,   // float
	VATTRIB_RADIUS       = 6,   // float
	VATTRIB_UVEC         = 7,   // vec3
	VATTRIB_MODEL_MATRIX = 8,   // Occupies locations 8-11

	NUM_VERTEX_ATTRIBS   = 9,

	// Vulkan only, and not listed in ShaderTypeInfo::attributes, which OpenGL indexes its attribute tables with
	VATTRIB_EFFECT_MOTION = 12, // vec4
};

// Shared shader type info — matches the original opengl_shader_type_t layout.
struct ShaderTypeInfo {
	shader_type type_id;

	const char *vert;
	const char *frag;
	const char *geo;

	SCP_vector<VertexAttributeLocation> attributes;

	const char* description;

	bool spirv_shader;

	// Compute shader file. Only Vulkan supports it. The entry then has no vertex or fragment shader.
	const char* comp = nullptr;
};

// Shared shader variant info — matches the original opengl_shader_variant_t layout.
struct ShaderVariantInfo {
	shader_type type_id;

	bool use_geometry_sdr;

	int flag;
	SCP_string flag_text;

	SCP_vector<VertexAttributeLocation> attributes;

	const char* description;
};

// Lookup helper: find type info by shader_type. Returns nullptr if not found.
const ShaderTypeInfo* shader_get_type_info(shader_type type);

// Lookup helper: find variant info by (type, flag). Returns nullptr if not found.
const ShaderVariantInfo* shader_get_variant_info(shader_type type, int flag);

/**
 * @brief Bitmask of the vertex attribute locations a shader type reads.
 *
 * One bit per location; VATTRIB_MODEL_MATRIX contributes bits 8-11 because a
 * mat4 input occupies four consecutive locations.
 */
uint32_t shader_vertex_input_mask(const ShaderTypeInfo& info);

// Iterate all variants matching type whose flag bit is set in flags.
void shader_for_each_active_variant(shader_type type, unsigned int flags, const std::function<void(const ShaderVariantInfo&)>& fn);

// Build the variant #define header for a shader given type+flags.
SCP_string shader_build_variant_defines(shader_type type, unsigned int flags);

// Returns FXAA preprocessor defines for the given AA mode.
// gather4_alpha: whether the backend supports textureGather.
SCP_string shader_get_fxaa_defines(AntiAliasMode aa_mode, bool gather4_alpha);

// Returns SMAA preprocessor defines (shading language + quality preset) for the given AA mode.
// glsl4: whether to target the SMAA_GLSL_4 codepath (textureGather-based diagonal search).
SCP_string shader_get_smaa_defines(AntiAliasMode aa_mode, bool glsl4);

// Returns the "#define NUM_SHADOW_CASCADES <n>\n" preprocessor define, sized to
// the current total cascade count (Num_shadow_cascades + Num_cockpit_shadow_cascades).
// Needed by any shader that references shadow cascade arrays (model, deferred
// lighting, shadow map generation), for both backends.
SCP_string shader_get_shadow_cascade_defines();

// Returns the "#define MAX_RT_SHADOW_LIGHTS <n>\n" preprocessor define, sized to
// Max_rt_shadow_lights. Needed by the MODEL shader's raytraced-shadow code path
// (main-f.sdr), for both backends -- harmless on OpenGL/non-raytraced builds since
// that code path only compiles in under MODEL_SDR_FLAG_RT_SHADOWS.
SCP_string shader_get_rt_shadow_light_limit_define();

// Whether this (type, flags) combination requires the GL_EXT_ray_query extension,
// and therefore a SPIR-V target-env new enough to support it (see
// VulkanShaderCompiler::compile()'s requiresRaytracing parameter). Centralized here
// since the two shader types that can request it (model materials, deferred
// lighting) each encode the raytraced-shadow bit differently.
bool shader_variant_requires_raytracing(shader_type type, unsigned int flags);
