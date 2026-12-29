#pragma once

#include "VulkanMemory.h"

#include <vulkan/vulkan.hpp>

namespace graphics::vulkan {

struct PostProcessContext;

/**
 * @brief Counters that a shader increases and the CPU reads some frames later
 *
 * The buffer has some regions with the same counters. The caller must use a different region for each frame in flight.
 */
class VulkanCounterBuffer {
public:
	// Does nothing if the buffer exists. Returns false after an error.
	bool create(const PostProcessContext& ctx, uint32_t counters, uint32_t regions);
	void destroy(const PostProcessContext& ctx);

	/**
	 * @brief Read the counters of a region, and set them to zero
	 *
	 * Call this only for a region of the current frame, before the GPU gets the commands. The renderer waits for the fence
	 * of the frame slot at the start of the frame, so the GPU does not use the region then.
	 * @param values Gets all counters of the region
	 */
	void collect(const PostProcessContext& ctx, uint32_t region, uint32_t* values);

	vk::DescriptorBufferInfo getRegion(uint32_t region) const;

private:
	vk::Buffer m_buffer;
	VulkanAllocation m_allocation;
	uint8_t* m_mapped = nullptr;
	size_t m_bytes = 0; // of the counters in one region
	vk::DeviceSize m_regionSize = 0;
};

} // namespace graphics::vulkan
