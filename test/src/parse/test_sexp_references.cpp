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

// in the editors a variable's node holds the variable's name, but CTEXT() gives its value
TEST(SexpReferences, renaming_leaves_a_variable_with_the_old_name_as_its_value_alone)
{
	init_sexp();
	const int saved_fred_running = Fred_running;
	Fred_running = 1;
	sexp_add_variable("Alpha", "target", SEXP_VARIABLE_STRING);

	char text[] = "( when "
				  "( and ( is-destroyed-delay 0 \"@target[Alpha]\" ) ( is-event-true-delay \"@target[Alpha]\" 0 ) "
				  "( is-event-true-delay \"Alpha\" 0 ) ) ( do-nothing ) )";
	char* saved_position = Mp;
	Mp = text;
	const int node = get_sexp_main();
	Mp = saved_position;
	ASSERT_GE(node, 0);

	update_sexp_references("Alpha", "Beta");
	update_sexp_references("Alpha", "Beta", OPF_EVENT_NAME);

	SCP_string result;
	convert_sexp_to_string(result, node, SEXP_SAVE_MODE);
	const size_t first = result.find("\"@target[Alpha]\"");
	EXPECT_NE(first, SCP_string::npos) << result;
	EXPECT_NE(result.find("\"@target[Alpha]\"", first + 1), SCP_string::npos) << result;
	EXPECT_NE(result.find("\"Beta\""), SCP_string::npos) << result;

	free_sexp2(node);
	init_sexp();
	Fred_running = saved_fred_running;
}
