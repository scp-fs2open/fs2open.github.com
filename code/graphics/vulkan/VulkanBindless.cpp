#include "VulkanBindless.h"

#include "VulkanConvert.h"
#include "VulkanTexture.h"

#include "bmpman/bmpman.h"
#include "graphics/grinternal.h"

#include <algorithm>
#include <array>

namespace graphics::vulkan {

namespace {

// Large mods load some thousand textures. The descriptor memory for this size is below 1 MB.
constexpr uint32_t MAX_BINDLESS_TEXTURES = 16384;
constexpr uint32_t MIN_BINDLESS_TEXTURES = 1024;

// Must match bindless.sdr
constexpr uint32_t BINDING_TEXTURES = 0;
constexpr uint32_t BINDING_SAMPLERS = 1;
constexpr uint32_t NUM_SAMPLERS = 2;

constexpr vk::ShaderStageFlags TABLE_STAGES = vk::ShaderStageFlagBits::eCompute;

VulkanBindlessTable* g_bindlessTable = nullptr;

uint64_t view_key(vk::ImageView view)
{
	return handleToU64(static_cast<VkImageView>(view));
}

} // namespace

VulkanBindlessTable* getBindlessTable()
{
	return g_bindlessTable;
}

void setBindlessTable(VulkanBindlessTable* table)
{
	g_bindlessTable = table;
}

uint32_t VulkanBindlessTable::capacityForDevice(vk::PhysicalDevice physicalDevice)
{
	const auto chain =
		physicalDevice.getProperties2<vk::PhysicalDeviceProperties2, vk::PhysicalDeviceDescriptorIndexingProperties>();
	const auto& limits = chain.get<vk::PhysicalDeviceDescriptorIndexingProperties>();

	// The other sets of a pipeline layout count against the same limits. Leave space for them.
	constexpr uint32_t RESERVED = 256;
	const uint32_t available = std::min({limits.maxPerStageDescriptorUpdateAfterBindSampledImages,
		limits.maxDescriptorSetUpdateAfterBindSampledImages,
		limits.maxPerStageUpdateAfterBindResources,
		limits.maxUpdateAfterBindDescriptorsInAllPools});
	if (available < MIN_BINDLESS_TEXTURES + RESERVED) {
		return 0;
	}
	return std::min(MAX_BINDLESS_TEXTURES, available - RESERVED);
}

bool VulkanBindlessTable::init(vk::Device device, VulkanTextureManager* textureManager, uint32_t capacity)
{
	m_device = device;
	m_textureManager = textureManager;
	m_fallbackView = textureManager->getFallbackTextureInfo2DArray().imageView;

	const auto sampler = [textureManager](vk::SamplerAddressMode mode) {
		return textureManager->getSampler(vk::Filter::eLinear, vk::Filter::eLinear, mode, true, 0.0f, true, 0.0f, true);
	};
	const std::array<vk::Sampler, NUM_SAMPLERS> samplers = {
		sampler(vk::SamplerAddressMode::eRepeat),
		sampler(vk::SamplerAddressMode::eClampToEdge),
	};

	std::array<vk::DescriptorSetLayoutBinding, 2> bindings;
	bindings[0].binding = BINDING_TEXTURES;
	bindings[0].descriptorType = vk::DescriptorType::eSampledImage;
	bindings[0].descriptorCount = capacity;
	bindings[0].stageFlags = TABLE_STAGES;
	bindings[1].binding = BINDING_SAMPLERS;
	bindings[1].descriptorType = vk::DescriptorType::eSampler;
	bindings[1].descriptorCount = NUM_SAMPLERS;
	bindings[1].stageFlags = TABLE_STAGES;
	bindings[1].pImmutableSamplers = samplers.data();

	const std::array<vk::DescriptorBindingFlags, 2> bindingFlags = {
		vk::DescriptorBindingFlagBits::ePartiallyBound | vk::DescriptorBindingFlagBits::eUpdateAfterBind |
			vk::DescriptorBindingFlagBits::eUpdateUnusedWhilePending,
		vk::DescriptorBindingFlags{},
	};
	vk::DescriptorSetLayoutBindingFlagsCreateInfo flagsInfo;
	flagsInfo.bindingCount = static_cast<uint32_t>(bindingFlags.size());
	flagsInfo.pBindingFlags = bindingFlags.data();

	vk::DescriptorSetLayoutCreateInfo layoutInfo;
	layoutInfo.pNext = &flagsInfo;
	layoutInfo.flags = vk::DescriptorSetLayoutCreateFlagBits::eUpdateAfterBindPool;
	layoutInfo.bindingCount = static_cast<uint32_t>(bindings.size());
	layoutInfo.pBindings = bindings.data();

	const std::array<vk::DescriptorPoolSize, 2> poolSizes = {{
		{vk::DescriptorType::eSampledImage, capacity},
		{vk::DescriptorType::eSampler, NUM_SAMPLERS},
	}};
	vk::DescriptorPoolCreateInfo poolInfo;
	poolInfo.flags = vk::DescriptorPoolCreateFlagBits::eUpdateAfterBind;
	poolInfo.maxSets = 1;
	poolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
	poolInfo.pPoolSizes = poolSizes.data();

	try {
		m_layout = m_device.createDescriptorSetLayoutUnique(layoutInfo);
		m_pool = m_device.createDescriptorPoolUnique(poolInfo);

		vk::DescriptorSetAllocateInfo allocInfo;
		allocInfo.descriptorPool = m_pool.get();
		allocInfo.descriptorSetCount = 1;
		allocInfo.pSetLayouts = &m_layout.get();
		m_set = m_device.allocateDescriptorSets(allocInfo).front();
	} catch (const vk::SystemError& e) {
		mprintf(("Vulkan: Failed to create the bindless texture table: %s\n", e.what()));
		shutdown();
		return false;
	}

	m_slots = std::make_unique<BindlessSlotAllocator>(capacity);
	writeSlots(0, capacity, m_fallbackView);

	mprintf(("Vulkan: Created the bindless texture table with %u slots\n", capacity));
	return true;
}

void VulkanBindlessTable::shutdown()
{
	m_slots.reset();
	m_set = nullptr;
	m_pool.reset();
	m_layout.reset();
}

VulkanBindlessTable::TextureRef VulkanBindlessTable::getTexture(int bitmapHandle)
{
	if (bitmapHandle < 0) {
		return {};
	}

	const auto* texture = m_textureManager->getTextureSlot(bitmapHandle);
	if (!texture || !texture->imageView) {
		if (!vulkan_preload(bitmapHandle, bm_get_tcache_type(bitmapHandle) == TCACHE_TYPE_AABITMAP)) {
			return {};
		}
		texture = m_textureManager->getTextureSlot(bitmapHandle);
	}

	if (!texture || !texture->imageView || texture->isCubemap || texture->is3D ||
		texture->currentLayout != vk::ImageLayout::eShaderReadOnlyOptimal) {
		return {};
	}
	if (texture->isRenderTarget && m_textureManager->getCurrentRenderTarget() == bitmapHandle) {
		return {};
	}

	const auto result = m_slots->acquire(view_key(texture->imageView));
	if (result.isNew) {
		writeSlots(result.slot, 1, texture->imageView);
	} else if (result.slot == BindlessSlotAllocator::FALLBACK_SLOT) {
		if (!m_reportedFull) {
			mprintf(("Vulkan: The bindless texture table is full (%u slots). Some textures show as white.\n",
				m_slots->capacity()));
			m_reportedFull = true;
		}
		return {};
	}

	return {result.slot, texture->arrayIndex, textureCanBeTransparent(texture->format, texture->bpp)};
}

uint32_t VulkanBindlessTable::releaseView(vk::ImageView view)
{
	return m_slots->release(view_key(view));
}

void VulkanBindlessTable::recycleSlot(uint32_t slot)
{
	// The old view is destroyed soon, so the descriptor must not refer to it
	writeSlots(slot, 1, m_fallbackView);
	m_slots->recycle(slot);
}

void VulkanBindlessTable::writeSlots(uint32_t firstSlot, uint32_t count, vk::ImageView view) const
{
	const SCP_vector<vk::DescriptorImageInfo> images(count,
		vk::DescriptorImageInfo(nullptr, view, vk::ImageLayout::eShaderReadOnlyOptimal));

	vk::WriteDescriptorSet write;
	write.dstSet = m_set;
	write.dstBinding = BINDING_TEXTURES;
	write.dstArrayElement = firstSlot;
	write.descriptorCount = count;
	write.descriptorType = vk::DescriptorType::eSampledImage;
	write.pImageInfo = images.data();
	m_device.updateDescriptorSets(write, nullptr);
}

} // namespace graphics::vulkan
