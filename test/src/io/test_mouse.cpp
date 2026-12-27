#include "io/mouse.h"

#include <gtest/gtest.h>

// Slow mouse movement can arrive as many events of less than a pixel each, which must add up rather than vanish
TEST(Mouse, SubPixelMotionAddsUp)
{
	mouse_reset_deltas();

	for (int i = 0; i < 5; ++i) {
		mouse_event(0.0f, 0.0f, 0.25f, -0.25f);
	}

	float dx = 0.0f;
	float dy = 0.0f;
	mouse_get_delta_float(&dx, &dy);
	EXPECT_FLOAT_EQ(dx, 1.25f);
	EXPECT_FLOAT_EQ(dy, -1.25f);

	int whole_dx = 0;
	mouse_get_delta(&whole_dx);
	EXPECT_EQ(whole_dx, 1);

	mouse_reset_deltas();
}

TEST(Mouse, SmallWheelMovementsAddUp)
{
	float pending = 0.0f;

	EXPECT_EQ(0, mousewheel_take_steps(pending, 0.25f));
	EXPECT_EQ(0, mousewheel_take_steps(pending, 0.5f));
	EXPECT_EQ(1, mousewheel_take_steps(pending, 0.5f));
	EXPECT_EQ(-2, mousewheel_take_steps(pending, -2.5f));
	EXPECT_FLOAT_EQ(-0.5f, pending);
}

// A wheel step on one axis must not keep a binding on the other axis firing
TEST(Mouse, WheelStepsAreUsedUpOnTheirOwnAxis)
{
	mouse_init();
	mouse_flush();

	mousewheel_motion(1.0f, 1.0f, false);
	EXPECT_EQ(1, mouse_down(MOUSE_WHEEL_UP));
	EXPECT_EQ(0, mouse_down(MOUSE_WHEEL_UP));
	EXPECT_EQ(1, mouse_down(MOUSE_WHEEL_RIGHT));
	EXPECT_EQ(0, mouse_down(MOUSE_WHEEL_RIGHT));

	mousewheel_motion(-1.0f, -1.0f, false);
	EXPECT_EQ(1, mouse_down(MOUSE_WHEEL_DOWN));
	EXPECT_EQ(0, mouse_down(MOUSE_WHEEL_DOWN));
	EXPECT_EQ(1, mouse_down(MOUSE_WHEEL_LEFT));
	EXPECT_EQ(0, mouse_down(MOUSE_WHEEL_LEFT));

	mouse_flush();
	mouse_close();
}
