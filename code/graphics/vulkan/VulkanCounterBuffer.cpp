#include "VulkanCounterBuffer.h"

#include "VulkanPostProcessing.h"

namespace graphics::vulkan {

bool VulkanCounterBuffer::create(const PostProcessContext& ctx, uint32_t counters, uint32_t regions)
{
	if (m_mapped != nullptr) {
		return true;
	}

	constexpr vk::DeviceSize ALIGNMENT = 256; // the largest minStorageBufferOffsetAlignment that Vulkan permits
	m_bytes = counters * sizeof(uint32_t);
	m_regionSize = (m_bytes + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;

	vk::BufferCreateInfo bufferInfo;
	bufferInfo.size = m_regionSize * regions;
	bufferInfo.usage = vk::BufferUsageFlagBits::eStorageBuffer;
	try {
		m_buffer = ctx.device.createBuffer(bufferInfo);
	} catch (const vk::SystemError& e) {
		mprintf(("Vulkan: Failed to create a counter buffer: %s\n", e.what()));
		return false;
	}
	if (!ctx.memoryManager->allocateBufferMemory(m_buffer, MemoryUsage::GpuToCpu, m_allocation)) {
		return false;
	}
	m_mapped = static_cast<uint8_t*>(ctx.memoryManager->mapMemory(m_allocation));
	if (m_mapped == nullptr) {
		return false;
	}
	memset(m_mapped, 0, static_cast<size_t>(bufferInfo.size));
	ctx.memoryManager->flushMemory(m_allocation, 0, VK_WHOLE_SIZE);
	return true;
}

void VulkanCounterBuffer::destroy(const PostProcessContext& ctx)
{
	if (m_mapped != nullptr) {
		ctx.memoryManager->unmapMemory(m_allocation);
		m_mapped = nullptr;
	}
	if (m_buffer) {
		ctx.device.destroyBuffer(m_buffer);
		m_buffer = nullptr;
	}
	if (m_allocation.isValid()) {
		ctx.memoryManager->freeAllocation(m_allocation);
	}
}

void VulkanCounterBuffer::collect(const PostProcessContext& ctx, uint32_t region, uint32_t* values)
{
	const vk::DeviceSize offset = region * m_regionSize;
	ctx.memoryManager->invalidateMemory(m_allocation, offset, m_regionSize);
	memcpy(values, m_mapped + offset, m_bytes);
	memset(m_mapped + offset, 0, m_bytes);
	ctx.memoryManager->flushMemory(m_allocation, offset, m_regionSize);
}

vk::DescriptorBufferInfo VulkanCounterBuffer::getRegion(uint32_t region) const
{
	return {m_buffer, region * m_regionSize, m_regionSize};
}

} // namespace graphics::vulkan
