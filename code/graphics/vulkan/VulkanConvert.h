#pragma once

#include "globalincs/pstypes.h"
#include "graphics/2d.h"
#include "graphics/material.h"

#include <type_traits>
#include <vulkan/vulkan.hpp>


namespace graphics::vulkan {

/**
 * @brief Convert FSO alpha blend mode to Vulkan blend factors
 * @param mode FSO blend mode
 * @param srcFactor Output source blend factor
 * @param dstFactor Output destination blend factor
 */
void convertBlendMode(gr_alpha_blend mode, vk::BlendFactor& srcFactor, vk::BlendFactor& dstFactor);

/**
 * @brief Convert FSO depth buffer type to Vulkan compare op and write mask
 * @param type FSO zbuffer type
 * @param compareOp Output compare operation
 * @param writeEnable Output depth write enable
 */
void convertDepthMode(gr_zbuffer_type type, vk::CompareOp& compareOp, bool& writeEnable);

/**
 * @brief Convert FSO stencil comparison function to Vulkan compare op
 * @param func FSO comparison function
 * @return Vulkan compare operation
 */
vk::CompareOp convertStencilCompare(ComparisionFunction func);

/**
 * @brief Convert FSO stencil operation to Vulkan stencil op
 * @param op FSO stencil operation
 * @return Vulkan stencil operation
 */
vk::StencilOp convertStencilOp(StencilOperation op);

/**
 * @brief Convert FSO primitive type to Vulkan topology
 * @param type FSO primitive type
 * @return Vulkan primitive topology
 */
vk::PrimitiveTopology convertPrimitiveType(primitive_type type);

/**
 * @brief Whether a topology may declare primitiveRestartEnable
 *
 * True for the strip/fan topologies. For list topologies the Vulkan spec requires
 * primitiveRestartEnable to be VK_FALSE unless VK_EXT_primitive_topology_list_restart is
 * enabled, which FSO does not request.
 */
bool topologySupportsPrimitiveRestart(vk::PrimitiveTopology topology);

/**
 * @brief Convert FSO cull mode to Vulkan cull mode
 * @param cullEnabled Whether culling is enabled
 * @return Vulkan cull mode flags
 */
vk::CullModeFlags convertCullMode(bool cullEnabled);

/**
 * @brief Check if a blend mode requires blending to be enabled
 * @param mode FSO blend mode
 * @return true if blending should be enabled
 */
bool isBlendingEnabled(gr_alpha_blend mode);

/**
 * @brief Create a complete color blend attachment state
 * @param mode FSO blend mode
 * @param coverageAlpha For targets composited as premultiplied alpha later: alpha accumulates as coverage instead of
 *        using the color factors, and additive modes leave it alone (matches opengl_state::SetCoverageAlpha)
 * @return Vulkan color blend attachment state
 */
vk::PipelineColorBlendAttachmentState createColorBlendAttachment(gr_alpha_blend mode,
	const bvec4& colorWriteMask = {true, true, true, true}, bool coverageAlpha = false);

/**
 * @brief Create depth stencil state create info
 * @param depthMode FSO depth buffer mode
 * @param stencilEnabled Whether stencil testing is enabled
 * @param stencilFunc Stencil comparison function
 * @param frontOp Front face stencil operations
 * @param backOp Back face stencil operations
 * @param stencilMask Stencil write mask
 * @return Vulkan depth stencil state create info
 */
vk::PipelineDepthStencilStateCreateInfo createDepthStencilState(
	gr_zbuffer_type depthMode,
	bool stencilEnabled = false,
	ComparisionFunction stencilFunc = ComparisionFunction::Always,
	const material::StencilOp* frontOp = nullptr,
	const material::StencilOp* backOp = nullptr,
	uint32_t stencilMask = 0xFF);

/**
 * @brief Create rasterization state create info
 * @param cullEnabled Whether back-face culling is enabled
 * @param fillMode Polygon fill mode (0 = fill, 1 = line, 2 = point)
 * @param frontFace Front face winding (true = CW, false = CCW)
 * @param depthBiasEnabled Whether depth bias (polygon offset) is enabled
 * @param depthClampEnabled Whether depth clamping (vs. clipping) is enabled
 * @return Vulkan rasterization state create info
 */
vk::PipelineRasterizationStateCreateInfo createRasterizationState(
	bool cullEnabled = true,
	int fillMode = 0,
	bool frontFaceCW = true,
	bool depthBiasEnabled = false,
	bool depthClampEnabled = false);

/**
 * @brief Whether a sampled texel of a texture can have an alpha value below 1
 *
 * Use this for an alpha test that must agree with the raster shaders, which use the sampled alpha.
 * bm_has_alpha_channel() is false for PCX and DXT1 files, although they can have transparent pixels.
 *
 * @param format The format of the image
 * @param bpp The bits per pixel of the uploaded data. 24-bit data gets an opaque alpha channel.
 */
bool textureCanBeTransparent(vk::Format format, int bpp);

// Non-dispatchable Vulkan handles (e.g. VkRenderPass) are pointers on 64-bit
// platforms but plain uint64_t on 32-bit ones (VK_USE_64_BIT_PTR_DEFINES), so
// the pointer/integer branch can't be collapsed into a single reinterpret_cast.
template <typename T>
inline uint64_t handleToU64(T handle)
{
	if constexpr (std::is_pointer_v<T>) {
		return reinterpret_cast<uint64_t>(handle);
	} else {
		return static_cast<uint64_t>(handle);
	}
}

} // namespace graphics::vulkan

