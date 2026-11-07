#pragma once

#include "globalincs/pstypes.h"

#include <cstddef>

using SPIRV_FLOAT_MAT_4x4 = matrix4;
using SPIRV_FLOAT_VEC4 = vec4;

#include "shader_structs.h"

namespace graphics {

/**
 * @file
 *
 * This file contains definitions for GPU uniform buffer structs. These structs must respect the std140 layout rules.
 * The complete rules for this can be found here: https://www.khronos.org/opengl/wiki/Interface_Block_(GLSL)#Explicit_variable_layout,
 * but the TL;DR here is that everything in here must be 16-byte aligned.
 */

// The camera that draws write motion vectors against. Only the Vulkan shaders declare it.
struct velocity_camera_data {
	matrix4 viewProj;
	matrix4 prevViewProj;
	float uvScale[2];
};

struct deferred_global_data {
	matrix4 inv_view_matrix;

	float invScreenWidth;
	float invScreenHeight;
	float nearPlane;
	// Fills the std140 slot before the vec3, so that rayViewOrigin starts on a 16-byte boundary.
	int padding0;

	// The ray-tracing inputs of the deferred pass, for raytraced shadows. They are
	// here and not in shadowCascadeParams, because the deferred pass always binds this block,
	// also when shadows are off. shadows_fill_deferred_global_data() (shadows.cpp) sets them.
	// rayViewOrigin has the same meaning as shadow_cascade_static_data::shadow_ray_view_origin.
	// The int after the vec3 fills the std140 padding of the vec3.
	vec3d rayViewOrigin;
	int rayCullMask;

	float rayBiasMin;
	float rayBiasMax;
	// std140 rounds the size of a block up to 16 bytes, and OpenGL binds exactly sizeof() bytes.
	float padding1;
	float padding2;
};
static_assert(offsetof(deferred_global_data, rayViewOrigin) == 80 && sizeof(deferred_global_data) == 112,
	"deferred_global_data must match the std140 layout of the globalDeferredData block in deferred-f.sdr");

/**
 * @brief Data for one deferred light rendering call
 */
struct deferred_light_data {
	vec3d diffuseLightColor;
	float coneAngle;

	vec3d lightDir;
	float coneInnerAngle;

	vec3d coneDir;
	int dualCone;

	vec3d scale;
	float lightRadius;

	int lightType;
	int enable_shadows;
	float sourceRadius;

	float pad0[1]; // Struct size must be 16-bytes aligned because we use vec3s
};

struct model_light {
	vec4 position;

	vec3d diffuse_color;
	int light_type;

	vec3d direction;
	float attenuation;

	float ml_sourceRadius;
	float pad0[3]; 
};

const size_t MAX_UNIFORM_LIGHTS = 8;

struct model_uniform_data {
	matrix4 modelViewMatrix;
	matrix4 modelMatrix;
	matrix4 viewMatrix;
	matrix4 projMatrix;
	matrix4 textureMatrix;

	vec4 color;

	model_light lights[MAX_UNIFORM_LIGHTS];

	float outlineWidth;
	float fogNear;
	float fogDensity;
	int buffer_matrix_offset;

	vec4 clip_equation;

	float thruster_scale;
	int use_clip_plane;
	int n_lights;
	float defaultGloss;

	vec3d ambientFactor;
	int desaturate;

	vec3d diffuseFactor;
	int blend_alpha;

	vec3d emissionFactor;
	int alphaGloss;

	int gammaSpec;
	int envGloss;
	int effect_num;
	int sBasemapIndex;

	vec4 fogColor;

	vec3d base_color;
	float anim_timer;

	vec3d stripe_color;
	float vpwidth;

	float vpheight;
	int team_glow_enabled;
	float znear;
	float zfar;

	int sGlowmapIndex;
	int sSpecmapIndex;
	int sNormalmapIndex;
	int sAmbientmapIndex;

	int sMiscmapIndex;
	float alphaMult;
	int flags;
	float pad;

	// Only the Vulkan shaders declare these, and they're past the end of the OpenGL block.
	matrix4 prevModelMatrix;
	velocity_camera_data velocity;
	int prev_transform_stride;
	float pad2;
};

const size_t model_uniform_data_size = sizeof(model_uniform_data);
const float mud_align = model_uniform_data_size / 16.0f;


struct shadow_uniform_data {
	matrix4 modelViewMatrix;
	matrix4 modelMatrix;
	vec4 clip_equation;
	int use_clip_plane;
	int buffer_matrix_offset;
	float pad[2];
};

const size_t shadow_uniform_data_size = sizeof(shadow_uniform_data);

struct shadow_cascade_static_data {
	int cascade_offset;
	int cascade_count;
	float rtShadowBiasMin;
	float rtShadowBiasMax;
	int rtShadowSampleCount;
	// Padding. The scalars must fill 32 bytes, so that std140 puts the following mat4
	// directly after them. Keep this struct and the shadowCascadeParams block in
	// shadow_cascade_params.sdr the same.
	int pad[3];
	matrix4 shadow_mv_matrix;

	// Position of the view-space origin (the camera) in TLAS-relative space. The RT shadow
	// ray origin is mat3(inverse(view)) * viewPos + shadow_ray_view_origin.
	//
	// The TLAS is not built in true world space: every instance is translated by
	// -Shadow_rt_tlas_origin (shadows.h) so all coordinates near the viewer stay small.
	// Float32 has ~1 mm steps at 10 km and ~8 mm at 100 km, which made cockpit-scale
	// shadows shimmer far from the mission origin. The CPU computes this value from
	// exact float differences instead of letting the shader add two large numbers. It is
	// the camera position minus Shadow_rt_tlas_origin for ordinary passes; the cockpit
	// pass renders in a different frame (view anchored at leaning_position, models offset
	// in that same un-translated frame, never combined with objp->pos), so there it also
	// includes the viewer ship's position -- see shadow_cascade_params_bind() (shadows.cpp)
	// and its callers for where this is set.
	//
	// Declared before shadow_ray_cull_mask so the trailing int packs into this vec3's
	// std140 alignment padding instead of needing a manual pad field (std140 gives a vec3
	// 16-byte alignment but only 12-byte size, so a following scalar fills the gap for free).
	vec3d shadow_ray_view_origin;

	// Ray cull mask for raytraced shadow queries (traceShadowRay()/shadows.sdr). Excludes
	// the viewer ship's own hull TLAS instance (TLAS_MASK_VIEWER_HULL, shadows.h) outside
	// the cockpit pass, matching the rasterized path's exclusion of Viewer_obj from the
	// main shadow cascades. Set in shadow_cascade_params_bind() (shadows.cpp).
	int shadow_ray_cull_mask;
};
static_assert(offsetof(shadow_cascade_static_data, shadow_mv_matrix) == 32,
	"shadow_cascade_static_data's scalar fields must total exactly 32 bytes to match std140's "
	"mat4 alignment -- update the shadowCascadeParams block in shadow_cascade_params.sdr "
	"if this changes.");
// Must match the GLSL shadowCascadeParams block's implicit std140 padding
// exactly (32 [5 leading scalars + 3 padding] + 64 [matrix4] + 12 [shadow_ray_view_origin]
// + 4 [shadow_ray_cull_mask, packed into the vec3's alignment padding] = 112) --
// shadow_cascade_params_bind() packs shadow_proj_matrix[] immediately after
// this struct via sizeof(), so a mismatch here silently shifts every cascade
// matrix in the buffer, in both backends.
static_assert(sizeof(shadow_cascade_static_data) == 112, "shadow_cascade_static_data must match the GLSL shadowCascadeParams layout (see comment above)");

enum class NanoVGShaderType: int32_t {
	FillGradient = 0, FillImage = 1, Simple = 2, Image = 3
};
struct nanovg_draw_data {
	float scissorMat[12]; // matrices are actually 3 vec4s

	float paintMat[12];

	vec4 innerCol;

	vec4 outerCol;

	vec2d scissorExt;
	vec2d scissorScale;

	vec2d extent;
	float radius;
	float feather;

	float strokeMult;
	float strokeThr;
	int texType;
	NanoVGShaderType type;

	vec2d viewSize;
	int texArrayIndex;

	float pad3;
};

struct decal_globals {
	matrix4 viewMatrix;
	matrix4 projMatrix;
	matrix4 invViewMatrix;
	matrix4 invProjMatrix;

	vec2d viewportSize;
	float pad1[2];
};

struct decal_info {
	int diffuse_index;
	int glow_index;
	int normal_index;
	int diffuse_blend_mode;

	int glow_blend_mode;
	float pad[3];
};

struct matrix_uniforms {
	matrix4 modelViewMatrix;
	matrix4 projMatrix;
};

struct movie_uniforms {
	float alpha;
	float pad[3];
};

namespace generic_data {

struct passthrough_data {
	int noTexturing;
	int srgb;

	float pad[2];
};

struct tonemapping_data {
	float exposure;
	int tonemapper;
	float x0; //from here on these are for the PPC tonemappers
	float y0;

	float x1;
	float toe_B;
	float toe_lnA;
	float sh_B;

	float sh_lnA;
	float sh_offsetX;
	float sh_offsetY;

	float hdr_paperwhite_nits;
	float hdr_peak_nits;
	float pad[3];
};

struct smaa_data {
	vec2d smaa_rt_metrics;

	float pad[2];
};

struct shield_impact_data {
	matrix4 shieldModelViewMatrix;
	matrix4 shieldProjMatrix;

	vec3d hitNormal;
	int srgb;

	vec4 color;

	int shieldMapIndex;

	float pad[3];
};

struct rocketui_data {
	matrix4 projMatrix;

	vec2d offset;
	int textured;
	int baseMapIndex;

	float horizontalSwipeOffset;

	float pad[3];
};

struct lightshaft_data {
	vec2d sun_pos;
	float density;
	float weight;

	float falloff;
	float intensity;
	float cp_intensity;

	float pad[1];
};

struct fxaa_data {
	float rt_w;
	float rt_h;

	float pad[2];
};

// Keep in sync with the literal array size in lensflare-v.sdr / lensflare-f.sdr!
constexpr int MAX_LENS_FLARE_INSTANCES = 64;

// Which of the three artifacts an instance slot draws, tagged in center.w.
// Mirrored by the LENS_QUAD_* defines in lensflare-v.sdr / lensflare-f.sdr; the
// emit_* helpers in graphics/lens_flare.cpp are the only writers.
constexpr float LENS_QUAD_GHOST = 0.0f;
constexpr float LENS_QUAD_STARBURST = 1.0f;
constexpr float LENS_QUAD_STREAK = 2.0f;

// One quad of the physically-based lens flare pass. The three kinds share this
// one slot layout but read it differently, so the field meanings are per-kind:
//
//                center            halfext          apscale/apoff     color
//   GHOST      xyz per-channel   xyz per-channel   xyz per-channel   rgb per-channel
//              centre along        half-extent       aperture-plane    intensity
//              the flare axis                        parametrization
//   STARBURST  x = the sun's     x = half-extent   unused            rgb intensity
//              image
//   STREAK     x = the sun's     x = half-length   unused            rgb tint
//              image             y = half-thickness
//
// Per-channel means red/green/blue in x/y/z. All positions and extents are in
// sensor-plane millimeters, along and around the flare axis -- except the
// streak, which is screen-horizontal and so carries a length and a thickness
// instead of three chromatic values.
struct lens_flare_instance_data {
	vec4 center;   // w = LENS_QUAD_*, the kind tag; see the table above for xyz
	vec4 halfext;
	vec4 apscale;
	vec4 apoff;
	vec4 color;
};

struct lens_flare_data {
	vec2d axis;      // unit flare axis in sensor space (sun -> screen center line)
	vec2d ndc_scale; // sensor units -> NDC (x, y incl. aspect)

	vec4 tint;       // rgb = sun color * visibility * lens intensity

	// Neither shader reads this -- the instance count comes from the draw call's
	// instance parameter. Kept because it occupies a std140 slot the rest of the
	// block is laid out around, and because it makes a captured frame readable.
	int n_instances;
	float squeeze; // anamorphic horizontal stretch of every footprint, 1.0 = spherical
	float pad[2];

	// The fragment shader declares this array too, and reads none of it: the
	// per-instance values reach it as flat varyings. It is declared there purely so
	// both stages agree on the block layout byte for byte. Splitting the per-draw
	// constants above into their own block would let the fragment stage stop
	// carrying ~5 KB it never touches, but it needs a second descriptor binding in
	// the Vulkan set template, so it is not the free change it looks like.
	lens_flare_instance_data instances[MAX_LENS_FLARE_INSTANCES];
};

// This block is mirrored by hand in lensflare-v.sdr / lensflare-f.sdr, and the
// two must agree byte for byte. Nothing else can check that -- the GLSL side is
// only compiled at runtime -- so at least make a field added here (or a scalar
// silently promoted past its std140 slot) stop the build instead of quietly
// misaligning `instances` and corrupting every quad the pass draws.
static_assert(sizeof(lens_flare_data) == 48 + 80 * MAX_LENS_FLARE_INSTANCES,
	"lens_flare_data no longer matches its std140 layout -- update the genericData block in "
	"lensflare-v.sdr and lensflare-f.sdr to match, then fix this size");

struct fog_data {
	vec3d fog_color;
	float fog_start;

	float fog_density;
	float zNear;
	float zFar;
	float clip_inf_dist;
	float clip_dist;

	float pad[3];
};

struct volumetric_fog_data {
	matrix4 p_inv;
	matrix4 v_inv;
	
	vec3d cameraPos;
	float zNear;
	
	vec3d globalLightDirection;
	float zFar;
	
	vec3d globalLightDiffuse;
	float stepsize;
	
	vec3d nebPos;
	float opacitydistance;
	
	vec3d nebSize;
	float alphalimit;

	float nebColor[3];
	float udfScale;
	
	float emissiveSpreadFactor;
	float emissiveIntensity;
	float emissiveFalloff;
	float henyeyGreensteinCoeff;
	
	float noiseColor[3];
	int directionalLightSampleSteps;
	
	float directionalLightStepSize;
	float noiseColorScale1;
	float noiseColorScale2;
	float noiseColorIntensity;
	
	float aspect;
	float fov;
	float pad[2];
};

struct msaa_data {
	int samples;
	float fov;
	float pad[2];
};

struct blur_data {
	float texSize;
	int level;

	float pad[2];
};

struct bloom_composition_data {
	float bloom_intensity;
	int levels;

	float pad[2];
};

struct effect_data {
	float window_width;
	float window_height;
	float nearZ;
	float farZ;

	int linear_depth;
	int srgb;
	int blend_alpha;

	float pad[1];

	// Past the end of the OpenGL block
	velocity_camera_data velocity;
	float pad2[2];
};

struct effect_distort_data {
	float window_width;
	float window_height;
	float use_offset;

	float pad[1];
};

struct batched_data {
	vec4 color;

	float intensity;

	float pad[3];

	// Past the end of the OpenGL block
	velocity_camera_data velocity;
	float pad2[2];
};

struct post_data {
	float timer;
	float noise_amount;
	float saturation;
	float brightness;

	float contrast;
	float film_grain;
	float tv_stripes;
	float cutoff;

	vec3d tint;
	float dither;

	vec3d custom_effect_vec3_a;
	float custom_effect_float_a;

	vec3d custom_effect_vec3_b;
	float custom_effect_float_b;
};

struct irrmap_data {
	int face;
};

// Final output-encode pass (gamma-correct-f.sdr). The SDR leg uses only `gamma`;
// the HDR10 leg (SDR_FLAG_GAMMA_HDR10 / HDR10_OUTPUT variant) additionally uses
// the paper-white and peak nits. `gamma` is field 0 so both legs read it from
// the same std140 offset.
struct gamma_encode_data {
	float gamma;
	float hdr_paperwhite_nits; // HDR10_OUTPUT only
	float hdr_peak_nits;       // HDR10_OUTPUT only
	float pad[1];
};

} // namespace generic_data

} // namespace graphics
