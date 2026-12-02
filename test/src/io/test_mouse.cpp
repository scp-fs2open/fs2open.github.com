#include "io/mouse.h"

#include <gtest/gtest.h>

// Slow mouse movement can arrive as many events of less than a pixel each, which must add up rather than truncate to zero
TEST(Mouse, SubPixelMotionAddsUp)
{
	mouse_reset_deltas();

	for (int i = 0; i < 4; ++i) {
		mouse_event(0.0f, 0.0f, 0.25f, -0.25f);
	}

	float dx = 0.0f;
	float dy = 0.0f;
	mouse_get_delta_float(&dx, &dy);
	EXPECT_FLOAT_EQ(dx, 1.0f);
	EXPECT_FLOAT_EQ(dy, -1.0f);

	int whole_dx = 0;
	mouse_get_delta(&whole_dx);
	EXPECT_EQ(whole_dx, 1);

	mouse_reset_deltas();
}
