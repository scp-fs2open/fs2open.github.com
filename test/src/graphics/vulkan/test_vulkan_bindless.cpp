#include <gtest/gtest.h>
#include <graphics/vulkan/VulkanBindlessSlots.h>

using graphics::vulkan::BindlessSlotAllocator;

constexpr uint32_t FALLBACK = BindlessSlotAllocator::FALLBACK_SLOT;

TEST(VulkanBindlessSlots, NeverAssignsTheFallbackSlot)
{
	BindlessSlotAllocator slots(4);
	for (uint64_t key = 1; key <= 3; ++key) {
		const auto result = slots.acquire(key);
		EXPECT_TRUE(result.isNew);
		EXPECT_NE(result.slot, FALLBACK);
		EXPECT_LT(result.slot, slots.capacity());
	}
}

// All frames of an animation have the same view
TEST(VulkanBindlessSlots, SameKeySharesOneSlot)
{
	BindlessSlotAllocator slots(4);
	const auto first = slots.acquire(7);
	const auto second = slots.acquire(7);
	EXPECT_TRUE(first.isNew);
	EXPECT_FALSE(second.isNew);
	EXPECT_EQ(first.slot, second.slot);
	EXPECT_EQ(slots.usedCount(), 1u);
}

TEST(VulkanBindlessSlots, FullTableGivesTheFallback)
{
	BindlessSlotAllocator slots(2);
	const auto only = slots.acquire(1);
	const auto overflow = slots.acquire(2);
	EXPECT_EQ(overflow.slot, FALLBACK);
	EXPECT_FALSE(overflow.isNew);
	// The failure must not change the slot of the first key
	EXPECT_EQ(slots.acquire(1).slot, only.slot);
}

// A frame in flight can read a released slot until recycle()
TEST(VulkanBindlessSlots, ReleasedSlotIsNotReusedBeforeRecycle)
{
	BindlessSlotAllocator slots(2);
	const uint32_t slot = slots.acquire(1).slot;
	EXPECT_EQ(slots.release(1), slot);
	EXPECT_EQ(slots.acquire(2).slot, FALLBACK);

	slots.recycle(slot);
	const auto reused = slots.acquire(2);
	EXPECT_TRUE(reused.isNew);
	EXPECT_EQ(reused.slot, slot);
}

TEST(VulkanBindlessSlots, ReleaseOfUnknownKeyDoesNothing)
{
	BindlessSlotAllocator slots(3);
	EXPECT_EQ(slots.release(99), FALLBACK);

	slots.acquire(1);
	EXPECT_NE(slots.release(1), FALLBACK);
	EXPECT_EQ(slots.release(1), FALLBACK);
}

// The driver can give the handle of a destroyed view to a new view
TEST(VulkanBindlessSlots, SameKeyGetsANewSlotAfterRelease)
{
	BindlessSlotAllocator slots(3);
	const uint32_t oldSlot = slots.acquire(1).slot;
	slots.release(1);

	const auto result = slots.acquire(1);
	EXPECT_TRUE(result.isNew);
	EXPECT_NE(result.slot, oldSlot);

	// The recycle of the old slot must not remove the new one
	slots.recycle(oldSlot);
	EXPECT_EQ(slots.acquire(1).slot, result.slot);
}
