
#pragma once

#include "globalincs/pstypes.h"
#include "VulkanConstants.h"
#include "VulkanMemory.h"

#include <vulkan/vulkan.hpp>
#include <functional>
#include <variant>


namespace graphics::vulkan {

/**
 * @brief Unified deferred resource deletion queue for Vulkan
 *
 * Resources that may still be referenced by in-flight command buffers are
 * queued here instead of being destroyed immediately. After waiting the
 * configured number of frames, they are safely destroyed.
 *
 * This prevents validation errors like "can't be called on VkImageView that
 * is currently in use by VkDescriptorSet".
 */
class VulkanDeletionQueue {
public:
	static constexpr uint32_t FRAMES_TO_WAIT = MAX_FRAMES_IN_FLIGHT;

	VulkanDeletionQueue() = default;
	~VulkanDeletionQueue();

	void init(vk::Device device, VulkanMemoryManager* memoryManager);
	void shutdown();

	/**
	 * @brief Queue a buffer for deferred destruction
	 */
	void queueBuffer(vk::Buffer buffer, VulkanAllocation allocation);

	/**
	 * @brief Queue an image for deferred destruction
	 */
	void queueImage(vk::Image image, VulkanAllocation allocation);

	/**
	 * @brief Queue an image view for deferred destruction
	 *
	 * This also releases the slot of the view in the bindless texture table.
	 */
	void queueImageView(vk::ImageView imageView);

	/**
	 * @brief Queue a framebuffer for deferred destruction
	 */
	void queueFramebuffer(vk::Framebuffer framebuffer);

	/**
	 * @brief Queue a render pass for deferred destruction
	 */
	void queueRenderPass(vk::RenderPass renderPass);

	/**
	 * @brief Queue a sampler for deferred destruction
	 */
	void queueSampler(vk::Sampler sampler);

	/**
	 * @brief Queue an acceleration structure for deferred destruction
	 *
	 * Needed for the raytraced-shadow TLAS: it's rebuilt (and its backing buffer
	 * resized) whenever the shadow-caster instance count grows, but the old
	 * handle may still be referenced by a descriptor set bound earlier in the
	 * very command buffer currently being recorded (not just prior in-flight
	 * frames) -- destroying it synchronously invalidates that command buffer.
	 */
	void queueAccelerationStructure(vk::AccelerationStructureKHR accelStruct);

	/**
	 * @brief Process pending destructions - call once per frame
	 *
	 * Decrements frame counters and destroys resources that have waited
	 * enough frames.
	 */
	void processDestructions();

	/**
	 * @brief Flush all pending destructions immediately
	 *
	 * Used during shutdown when we know the device is idle.
	 */
	void flushAll();

private:
	struct PendingBuffer {
		vk::Buffer buffer;
		VulkanAllocation allocation;
	};

	struct PendingImage {
		vk::Image image;
		VulkanAllocation allocation;
	};

	// A slot of the bindless texture table. It becomes free when no frame in flight can read it.
	struct PendingBindlessSlot {
		uint32_t slot;
	};

	using PendingResource = std::variant<
		PendingBuffer,
		PendingImage,
		PendingBindlessSlot,
		vk::ImageView,
		vk::Framebuffer,
		vk::RenderPass,
		vk::Sampler,
		vk::AccelerationStructureKHR
	>;

	struct PendingDestruction {
		PendingResource resource;
		uint32_t framesRemaining;
	};

	void destroyResource(const PendingResource& resource);

	// Shared body for the handle-only queue methods: drop null handles and
	// push with a fresh frame countdown. queueBuffer/queueImage differ only in
	// that they additionally carry a VulkanAllocation, so they stay separate.
	template <typename T>
	void queueHandle(T handle)
	{
		Assertion(m_initialized, "VulkanDeletionQueue::queue* called before initialization!");
		if (!handle) {
			return;
		}
		PendingDestruction pending;
		pending.resource = handle;
		pending.framesRemaining = FRAMES_TO_WAIT;
		m_pendingDestructions.push_back(pending);
	}

	vk::Device m_device;
	VulkanMemoryManager* m_memoryManager = nullptr;
	SCP_vector<PendingDestruction> m_pendingDestructions;
	bool m_initialized = false;
};

// Global deletion queue instance
VulkanDeletionQueue* getDeletionQueue();
void setDeletionQueue(VulkanDeletionQueue* queue);

} // namespace graphics::vulkan

