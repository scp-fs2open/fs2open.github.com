#pragma once

#include "VulkanBindlessSlots.h"

#include <vulkan/vulkan.hpp>

namespace graphics::vulkan {

class VulkanTextureManager;

/**
 * @brief One descriptor set that gives shaders access to all loaded 2D textures by index
 *
 * The shader side is in bindless.sdr. The set has an array of 2D array textures and two samplers.
 * One set serves all frames in flight. Update-after-bind lets the engine write a slot that no
 * pending frame reads.
 *
 * The image view identifies a slot. VulkanDeletionQueue::queueImageView() releases the slot, so
 * each code path that replaces or frees a texture also releases its slot.
 */
class VulkanBindlessTable {
  public:
	// Set number of the table in each pipeline layout that uses it
	static constexpr uint32_t SET_INDEX = 0;

	/**
	 * @brief The table size for a device
	 * @return 0 if the device limits are too low for a useful table
	 */
	static uint32_t capacityForDevice(vk::PhysicalDevice physicalDevice);

	bool init(vk::Device device, VulkanTextureManager* textureManager, uint32_t capacity);
	void shutdown();

	struct TextureRef {
		uint32_t slot = BindlessSlotAllocator::FALLBACK_SLOT;
		uint32_t layer = 0; // the animation frame
		bool canBeTransparent = false; // see textureCanBeTransparent()
	};

	/**
	 * @brief Get the table reference of a bitmap. Uploads the bitmap if it is not resident.
	 *
	 * Call this outside a render pass, for each frame that uses the texture. Do not keep the
	 * result for a later frame, because the texture can be freed or replaced.
	 *
	 * @return The fallback texture for a cubemap, a 3D texture, the active render target, or an
	 *         invalid handle
	 */
	TextureRef getTexture(int bitmapHandle);

	/**
	 * @brief Remove a view from the table. For VulkanDeletionQueue only.
	 * @return The retired slot, or the fallback slot if the view is not in the table
	 */
	uint32_t releaseView(vk::ImageView view);

	/**
	 * @brief Make a retired slot free after its last possible use. For VulkanDeletionQueue only.
	 */
	void recycleSlot(uint32_t slot);

	vk::DescriptorSetLayout setLayout() const { return m_layout.get(); }
	vk::DescriptorSet set() const { return m_set; }

  private:
	void writeSlots(uint32_t firstSlot, uint32_t count, vk::ImageView view) const;

	vk::Device m_device;
	VulkanTextureManager* m_textureManager = nullptr;
	vk::UniqueDescriptorSetLayout m_layout;
	vk::UniqueDescriptorPool m_pool;
	vk::DescriptorSet m_set;
	vk::ImageView m_fallbackView;
	std::unique_ptr<BindlessSlotAllocator> m_slots;
	bool m_reportedFull = false;
};

// Null if the device does not support the table
VulkanBindlessTable* getBindlessTable();
void setBindlessTable(VulkanBindlessTable* table);

} // namespace graphics::vulkan
