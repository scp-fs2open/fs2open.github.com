#pragma once

#include "globalincs/pstypes.h"

namespace graphics::vulkan {

/**
 * @brief Assigns the slots of the bindless texture table to image views
 *
 * This class makes no Vulkan calls. The key identifies an image view.
 *
 * A slot has three states: free, in use, and retired. A released slot stays retired until recycle(),
 * because a frame in flight can still read it.
 */
class BindlessSlotAllocator {
  public:
	// Slot 0 always holds the fallback texture. Thus a zero index in shader data is safe to read.
	static constexpr uint32_t FALLBACK_SLOT = 0;

	explicit BindlessSlotAllocator(uint32_t capacity);

	struct Result {
		uint32_t slot = FALLBACK_SLOT;
		bool isNew = false; // the caller must write the descriptor of the slot
	};

	/**
	 * @brief Get the slot of a key. Assigns a free slot if the key has none.
	 * @return The fallback slot if no slot is free
	 */
	Result acquire(uint64_t key);

	/**
	 * @brief Remove a key and retire its slot
	 * @return The retired slot, or FALLBACK_SLOT if the key has no slot
	 */
	uint32_t release(uint64_t key);

	/**
	 * @brief Make a retired slot free. Call this when no frame in flight can read the slot.
	 */
	void recycle(uint32_t slot);

	uint32_t capacity() const { return m_capacity; }
	uint32_t usedCount() const { return static_cast<uint32_t>(m_slots.size()); }

  private:
	uint32_t m_capacity;
	uint32_t m_nextUnused = FALLBACK_SLOT + 1; // slots from here on were never in use
	SCP_vector<uint32_t> m_free;
	SCP_unordered_set<uint32_t> m_retired;
	SCP_unordered_map<uint64_t, uint32_t> m_slots;
};

} // namespace graphics::vulkan
