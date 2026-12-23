#include "VulkanBindlessSlots.h"

namespace graphics::vulkan {

BindlessSlotAllocator::BindlessSlotAllocator(uint32_t capacity) : m_capacity(capacity)
{
	Assertion(capacity > FALLBACK_SLOT, "The bindless table must have space for the fallback slot!");
}

BindlessSlotAllocator::Result BindlessSlotAllocator::acquire(uint64_t key)
{
	const auto it = m_slots.find(key);
	if (it != m_slots.end()) {
		return {it->second, false};
	}

	uint32_t slot;
	if (!m_free.empty()) {
		slot = m_free.back();
		m_free.pop_back();
	} else if (m_nextUnused < m_capacity) {
		slot = m_nextUnused++;
	} else {
		return {};
	}

	m_slots.emplace(key, slot);
	return {slot, true};
}

uint32_t BindlessSlotAllocator::release(uint64_t key)
{
	const auto it = m_slots.find(key);
	if (it == m_slots.end()) {
		return FALLBACK_SLOT;
	}

	const uint32_t slot = it->second;
	m_slots.erase(it);
	m_retired.insert(slot);
	return slot;
}

void BindlessSlotAllocator::recycle(uint32_t slot)
{
	if (m_retired.erase(slot) == 0) {
		Assertion(false, "Bindless slot %u is not retired!", slot);
		return;
	}
	m_free.push_back(slot);
}

} // namespace graphics::vulkan
