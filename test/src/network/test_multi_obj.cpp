#include "io/timer.h"
#include "network/multi_obj.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace {

const int NOW = 10000;
const int FRAME_MS = 8;

void fill_ring(TIMESTAMP (&stamps)[MAX_FRAMES_RECORDED], const int cur_frame_index)
{
	int frame = cur_frame_index;
	for (int i = 0; i < MAX_FRAMES_RECORDED; i++) {
		stamps[frame] = TIMESTAMP(NOW - i * FRAME_MS);
		frame = (frame == 0) ? MAX_FRAMES_RECORDED - 1 : frame - 1;
	}
}

SCP_vector<int> frames_between(const int cur_frame_index, const int lower_offset, const int upper_offset)
{
	TIMESTAMP stamps[MAX_FRAMES_RECORDED];
	fill_ring(stamps, cur_frame_index);
	auto frames =
		multi_ship_record_frames_between(stamps, TIMESTAMP(NOW + lower_offset), TIMESTAMP(NOW + upper_offset));
	std::sort(frames.begin(), frames.end());
	return frames;
}

} // namespace

TEST(MultiShipRecordFramesBetween, RangeInMiddleWithUpperLimitInFuture)
{
	const SCP_vector<int> expected = {10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20};
	EXPECT_EQ(frames_between(20, -10 * FRAME_MS, 2 * FRAME_MS), expected);
}

TEST(MultiShipRecordFramesBetween, RangeWrapsPastEndOfArray)
{
	const SCP_vector<int> expected = {0, 1, MAX_FRAMES_RECORDED - 3, MAX_FRAMES_RECORDED - 2, MAX_FRAMES_RECORDED - 1};
	EXPECT_EQ(frames_between(3, -6 * FRAME_MS, -2 * FRAME_MS), expected);
}

TEST(MultiShipRecordFramesBetween, NoFrameInRange)
{
	EXPECT_TRUE(frames_between(20, -10 * FRAME_MS - 3, -10 * FRAME_MS - 1).empty());
}

TEST(MultiShipRecordFramesBetween, OnlyCurrentFrameInRange)
{
	const SCP_vector<int> expected = {20};
	EXPECT_EQ(frames_between(20, -FRAME_MS / 2, 3 * FRAME_MS), expected);
}

TEST(MultiShipRecordFramesBetween, UpperLimitInPastLeavesNewerFramesAlone)
{
	const SCP_vector<int> expected = {10, 11, 12, 13, 14, 15};
	EXPECT_EQ(frames_between(20, -10 * FRAME_MS, -5 * FRAME_MS), expected);
}
