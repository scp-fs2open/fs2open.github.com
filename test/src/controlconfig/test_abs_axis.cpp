
#include <gtest/gtest.h>

#include <controlconfig/controlsconfig.h>
#include <io/key.h>
#include <io/mouse.h>

#include "util/FSTestFixture.h"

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

class AbsAxisReadings : public test::FSTestFixture
{
  public:
	AbsAxisReadings() : test::FSTestFixture(INIT_CFILE) {}

  protected:
	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		control_config_common_init();
		key_init();
		saved_mouse_to_fly = Use_mouse_to_fly;
		mouse_reset_deltas();
		control_reset_axes();
	}

	void TearDown() override
	{
		key_flush();
		key_close();
		mouse_reset_deltas();
		Use_mouse_to_fly = saved_mouse_to_fly;
		control_reset_axes();
		control_config_common_close();
		test::FSTestFixture::TearDown();
	}

	static void bind_throttle(const CC_bind &bind)
	{
		Control_config[JOY_ABS_THROTTLE_AXIS].first = bind;
		Control_config[JOY_ABS_THROTTLE_AXIS].second = CC_bind();
	}

	static int read_throttle()
	{
		int axes[Action::NUM_VALUES] = {0};
		control_get_axes_readings(axes, 1.0f / 60.0f);
		mouse_reset_deltas();
		return axes[Action::ABS_THROTTLE];
	}

	bool saved_mouse_to_fly = false;
};

// With mouse flight on, a Joy-0 bind also reads the mouse, whose deltas must not be inverted as positions
TEST_F(AbsAxisReadings, inverted_mouse_flight_bind_follows_the_mouse)
{
	Use_mouse_to_fly = true;
	bind_throttle(CC_bind(CID_JOY0, JOY_Y_AXIS, CCF_AXIS | CCF_INVERTED));

	ASSERT_EQ(F1_0 / 2, read_throttle());

	mouse_event(0.0f, 0.0f, 0.0f, 10.0f);
	ASSERT_LT(read_throttle(), F1_0 / 2);
}

// A key code is outside the axis range, so keys must be handled before the axis bounds check
TEST_F(AbsAxisReadings, key_is_a_two_position_lever)
{
	Use_mouse_to_fly = false;
	bind_throttle(CC_bind(CID_KEYBOARD, KEY_A));

	ASSERT_EQ(0, read_throttle());

	key_mark(KEY_A, 1, 0);
	ASSERT_EQ(F1_0, read_throttle());

	key_mark(KEY_A, 0, 0);
	ASSERT_EQ(0, read_throttle());
}

// Once another input has set the value, a key only overrides it while held
TEST_F(AbsAxisReadings, released_key_gives_way_to_the_mouse)
{
	Use_mouse_to_fly = false;
	Control_config[JOY_ABS_THROTTLE_AXIS].first = CC_bind(CID_KEYBOARD, KEY_A);
	Control_config[JOY_ABS_THROTTLE_AXIS].second = CC_bind(CID_MOUSE, MOUSE_Y_AXIS, CCF_AXIS);

	// the mouse nudges from the released key's end, not from the centered default
	mouse_event(0.0f, 0.0f, 0.0f, 10.0f);
	const int mouse_value = read_throttle();
	ASSERT_GT(mouse_value, 0);
	ASSERT_LT(mouse_value, F1_0 / 4);

	key_mark(KEY_A, 1, 0);
	ASSERT_EQ(F1_0, read_throttle());

	key_mark(KEY_A, 0, 0);
	ASSERT_EQ(mouse_value, read_throttle());
}
