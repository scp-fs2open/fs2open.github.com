
#include <gtest/gtest.h>

#include <controlconfig/controlsconfig.h>

namespace
{
const int THRESHOLD = abs_axis_state::TAKEOVER_THRESHOLD;
}

TEST(AbsAxisStateTests, first_reading_takes_control)
{
	abs_axis_state state;

	state.update_position(0, 1000);

	ASSERT_EQ(1000, state.value);
	ASSERT_EQ(0, state.active);
}

TEST(AbsAxisStateTests, active_source_tracks_below_threshold)
{
	abs_axis_state state;

	state.update_position(0, 1000);
	state.update_position(0, 1001);

	ASSERT_EQ(1001, state.value);
	ASSERT_EQ(0, state.active);
}

TEST(AbsAxisStateTests, new_source_does_not_take_control)
{
	abs_axis_state state;

	state.update_position(0, 1000);
	state.update_position(1, 50000);

	ASSERT_EQ(1000, state.value);
	ASSERT_EQ(0, state.active);
}

TEST(AbsAxisStateTests, idle_source_does_not_take_control)
{
	abs_axis_state state;

	state.update_position(0, 1000);
	state.update_position(1, 50000);

	// jitter on the second source
	state.update_position(0, 1000);
	state.update_position(1, 50000 + THRESHOLD);

	ASSERT_EQ(1000, state.value);
	ASSERT_EQ(0, state.active);
}

TEST(AbsAxisStateTests, moved_source_takes_control)
{
	abs_axis_state state;

	state.update_position(0, 1000);
	state.update_position(1, 50000);

	state.update_position(0, 1000);
	state.update_position(1, 50000 + THRESHOLD + 1);

	ASSERT_EQ(50000 + THRESHOLD + 1, state.value);
	ASSERT_EQ(1, state.active);

	// and the first source must now move to take it back
	state.update_position(0, 1000 + THRESHOLD);

	ASSERT_EQ(50000 + THRESHOLD + 1, state.value);
	ASSERT_EQ(1, state.active);

	state.update_position(0, 1000 + THRESHOLD + 1);

	ASSERT_EQ(1000 + THRESHOLD + 1, state.value);
	ASSERT_EQ(0, state.active);
}

// Without the abs() in the takeover check, a lever moving down could never take control back
TEST(AbsAxisStateTests, source_moving_down_takes_control)
{
	abs_axis_state state;

	state.update_position(0, 30000);
	state.update_position(1, 10000);

	state.update_position(1, 10000 - THRESHOLD);

	ASSERT_EQ(30000, state.value);
	ASSERT_EQ(0, state.active);

	state.update_position(1, 10000 - THRESHOLD - 1);

	ASSERT_EQ(10000 - THRESHOLD - 1, state.value);
	ASSERT_EQ(1, state.active);
}

TEST(AbsAxisStateTests, source_must_move_to_retake_control_from_delta)
{
	abs_axis_state state;

	state.update_position(0, 20000);
	state.update_delta(5000.0f);

	// the lever is still where it was
	state.update_position(0, 20000 + THRESHOLD);

	ASSERT_EQ(25000, state.value);
	ASSERT_EQ(-1, state.active);

	state.update_position(0, 20000 + THRESHOLD + 1);

	ASSERT_EQ(20000 + THRESHOLD + 1, state.value);
	ASSERT_EQ(0, state.active);
}

TEST(AbsAxisStateTests, reset_returns_to_center)
{
	abs_axis_state state;

	state.update_position(0, 1000);
	state.update_position(1, 50000);
	state.reset();

	ASSERT_EQ(F1_0 / 2, state.value);
	ASSERT_EQ(-1, state.active);

	// after a reset, the first reading takes control again, from either source
	state.update_position(1, 50000);

	ASSERT_EQ(50000, state.value);
	ASSERT_EQ(1, state.active);
}

TEST(AbsAxisStateTests, clear_anchors_keeps_source_in_control)
{
	abs_axis_state state;

	state.update_position(0, 1000);
	state.update_position(1, 50000);
	state.update_position(1, 50000 + THRESHOLD + 1);
	state.clear_anchors();

	ASSERT_EQ(50000 + THRESHOLD + 1, state.value);
	ASSERT_EQ(1, state.active);

	// e.g. the idle lever was inverted: it reports again without taking control
	state.update_position(0, F1_0 - 1000);

	ASSERT_EQ(50000 + THRESHOLD + 1, state.value);
	ASSERT_EQ(1, state.active);

	// the lever in control applies its new reading at once
	state.update_position(1, F1_0 - 50000);

	ASSERT_EQ(F1_0 - 50000, state.value);
	ASSERT_EQ(1, state.active);
}

// With the mouse in control no lever is active, so only value_set stops a rebound lever's first reading from taking the value
TEST(AbsAxisStateTests, clear_anchors_keeps_value_from_delta)
{
	abs_axis_state state;

	state.update_position(0, 20000);
	state.update_delta(5000.0f);
	state.clear_anchors();

	ASSERT_EQ(25000, state.value);
	ASSERT_EQ(-1, state.active);

	// the lever reports again without taking the value from the mouse
	state.update_position(0, 20000);

	ASSERT_EQ(25000, state.value);
	ASSERT_EQ(-1, state.active);

	state.update_position(0, 20000 + THRESHOLD + 1);

	ASSERT_EQ(20000 + THRESHOLD + 1, state.value);
	ASSERT_EQ(0, state.active);
}
