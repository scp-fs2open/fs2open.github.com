#include "VulkanRaytracingScene.h"

#include "model/model.h"
#include "model/modelrender.h"

namespace graphics::vulkan {

uint32_t packVertexLayout(size_t stride, size_t uv, size_t normal, size_t tangent, size_t position)
{
	uint32_t packed = 0;
	uint32_t shift = 0;
	for (const size_t value : {stride, uv, normal, tangent, position}) {
		Assertion(value % 4 == 0 && value / 4 < 64, "Vertex offset " SIZE_T_ARG " does not fit into a hit record!", value);
		packed |= static_cast<uint32_t>(value / 4) << shift;
		shift += 6;
	}
	return packed;
}

uint64_t rtVisibleTextureMaps(const polymodel* pm, const vertex_buffer& buffer, const model_render_params& params)
{
	static_assert(MAX_MODEL_TEXTURES <= 64);
	const auto& replacements = params.get_replacement_textures();

	uint64_t visible = 0;
	for (const buffer_data& bucket : buffer.tex_buf) {
		const int tmap_num = bucket.texture;
		if (bucket.n_verts < 3 || tmap_num < 0 || pm->maps[tmap_num].is_transparent) {
			continue;
		}

		int base = params.get_base_texture_override().value_or(pm->maps[tmap_num].textures[TM_BASE_TYPE].GetTexture());
		if (replacements != nullptr) {
			const int replacement = (*replacements)[tmap_num * TM_NUM_TYPES + TM_BASE_TYPE];
			if (replacement >= 0 || replacement == REPLACE_WITH_INVISIBLE) {
				base = replacement;
			}
		}

		if (base >= 0) {
			visible |= uint64_t{1} << tmap_num;
		}
	}
	return visible;
}

bool isBucketVisible(const buffer_data& bucket, uint64_t texture_maps)
{
	return bucket.n_verts >= 3 && bucket.texture >= 0 && (texture_maps & (uint64_t{1} << bucket.texture)) != 0;
}

BlasScratchPlan planBlasScratch(const SCP_vector<uint64_t>& sizes, uint64_t alignment, uint64_t limit)
{
	BlasScratchPlan plan;
	uint64_t cursor = 0;
	for (size_t i = 0; i < sizes.size(); ++i) {
		const uint64_t size = (sizes[i] + alignment - 1) / alignment * alignment;
		if (i == 0 || cursor + size > limit) {
			plan.batchStarts.push_back(i);
			cursor = 0;
		}
		plan.offsets.push_back(cursor);
		cursor += size;
		plan.size = std::max(plan.size, cursor);
	}
	return plan;
}

} // namespace graphics::vulkan
