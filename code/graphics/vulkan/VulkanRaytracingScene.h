#pragma once

#include "globalincs/pstypes.h"

class model_render_params;
class polymodel;
class vertex_buffer;
class buffer_data;

namespace graphics::vulkan {

/**
 * @brief The data that a ray needs about one geometry of a TLAS instance
 *
 * The first record of an instance is its instanceCustomIndex. Add the geometry index of the hit to get the
 * record of the hit. The layout must match RtGeometryRecord in rt-scene.sdr.
 */
struct RtGeometryRecord {
	enum Flags : uint32_t {
		LARGE_INDEX = 1 << 0, // 32-bit indices, otherwise 16-bit
		REJECT = 1 << 1,      // Not an opaque surface in the raster path. Only shadow rays can hit it.
		ALPHA_TEST = 1 << 2,  // The base texture can have transparent texels
		LIT = 1 << 3,
		CULL_BACK_FACE = 1 << 4,
		SPEC_GLOSS = 1 << 5, // The specular texture is a reflectance map with gloss in the alpha channel
		TEAM_COLOR = 1 << 6,
		TEAM_GLOW = 1 << 7,
		CLAMP = 1 << 8, // Texture addressing mode, otherwise repeat
		DESATURATE = 1 << 9,
		FIRST_TEXTURE = 1 << 16, // One flag for each entry of TextureIndex. An absent texture has no flag.
	};
	enum TextureIndex { BASE, GLOW, SPECULAR, NORMAL, AMBIENT, MISC, NUM_TEXTURES };

	// Device addresses, low word first. The vertex address already contains the base vertex.
	uint32_t vertexAddress[2] = {};
	uint32_t indexAddress[2] = {};
	uint32_t flags = 0;
	uint32_t vertexLayout = 0; // see packVertexLayout()
	uint32_t color = 0xFFFFFFFF; // RGBA8, red in the low byte
	uint32_t textures[NUM_TEXTURES] = {}; // bindless slot in the low half, layer in the high half
	float teamBase[3] = {};
	float teamStripe[3] = {};
	uint32_t pad = 0;
};
static_assert(sizeof(RtGeometryRecord) == 80);

/**
 * @brief A light of the scene for the path tracer. The layout must match RtLight in path-tracing.sdr.
 */
struct RtLight {
	enum Flags : uint32_t {
		SHADOW = 1 << 0, // The raster path gives this light a shadow
		DUAL_CONE = 1 << 1,
	};

	vec3d position = {}; // Relative to the TLAS origin. Directional: the unit vector to the light. Tube: one end.
	float radius = 0.0f;
	vec3d color = {};
	int type = 0; // Light_Type
	vec3d axis = {}; // Cone: the unit direction. Tube: the vector to the other end.
	float sourceRadius = 0.0f;
	float coneAngle = 0.0f; // cosines
	float coneInnerAngle = 0.0f;
	uint32_t flags = 0;
	uint32_t pad = 0;
};
static_assert(sizeof(RtLight) == 64);

// Packs the vertex stride and the attribute offsets into 6 bits each. The unit is 4 bytes.
uint32_t packVertexLayout(size_t stride, size_t uv, size_t normal, size_t tangent, size_t position);

/**
 * @brief The opaque texture maps of a submodel that are visible, as a bit mask of texture map indices
 *
 * This is the same rule as in the shadow map pass (shadow_render_list::add_model_draws()). It does not use the
 * fade or the debug flags of the object, because such an object still has a shadow.
 */
uint64_t rtVisibleTextureMaps(const polymodel* pm, const vertex_buffer& buffer, const model_render_params& params);

// Whether a bucket of a submodel is part of its BLAS
bool isBucketVisible(const buffer_data& bucket, uint64_t texture_maps);

// How the BLAS builds of one call share a scratch buffer
struct BlasScratchPlan {
	SCP_vector<uint64_t> offsets;     // one for each build
	SCP_vector<size_t> batchStarts;   // index of the first build of each batch
	uint64_t size = 0;                // the necessary buffer size, without the padding for the base address
};

/**
 * @brief Divide BLAS builds into batches that use the same scratch memory one after the other
 * @param limit Maximum scratch size of a batch. A single build that needs more gets its own batch.
 */
BlasScratchPlan planBlasScratch(const SCP_vector<uint64_t>& sizes, uint64_t alignment, uint64_t limit);

} // namespace graphics::vulkan
