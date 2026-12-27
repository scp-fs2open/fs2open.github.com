#include <gtest/gtest.h>

#include "parse/parselo.h"
#include "parse/sexp.h"

// an event, goal or message may have the same name as a ship, and must keep it when the ship is renamed
TEST(SexpReferences, renaming_a_ship_leaves_events_goals_and_messages_alone)
{
	init_sexp();

	char text[] = "( when "
				  "( and ( is-destroyed-delay 0 \"Alpha\" ) ( is-event-true-delay \"Alpha\" 0 ) ( is-goal-true-delay \"Alpha\" 0 ) ) "
				  "( send-message \"Alpha\" \"High\" \"Alpha\" ) )";
	char* saved_position = Mp;
	Mp = text;
	const int node = get_sexp_main();
	Mp = saved_position;
	ASSERT_GE(node, 0);

	update_sexp_references("Alpha", "Beta");

	SCP_string result;
	convert_sexp_to_string(result, node, SEXP_SAVE_MODE);
	EXPECT_NE(result.find("is-destroyed-delay 0 \"Beta\""), SCP_string::npos) << result;
	EXPECT_NE(result.find("is-event-true-delay \"Alpha\""), SCP_string::npos) << result;
	EXPECT_NE(result.find("is-goal-true-delay \"Alpha\""), SCP_string::npos) << result;
	EXPECT_NE(result.find("send-message \"Beta\" \"High\" \"Alpha\""), SCP_string::npos) << result;

	free_sexp2(node);
}
