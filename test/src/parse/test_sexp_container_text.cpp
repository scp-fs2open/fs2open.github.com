#include <gtest/gtest.h>

#include "globalincs/systemvars.h"
#include "parse/parselo.h"
#include "parse/sexp.h"
#include "parse/sexp_container.h"

static void set_list(const char* name, const SCP_list<SCP_string>& data)
{
	sexp_container list;
	list.container_name = name;
	list.type = ContainerType::LIST | ContainerType::STRING_DATA;
	list.list_data = data;
	SCP_vector<sexp_container> containers = {list};
	update_sexp_containers(containers, {});
}

static int parse_sexp(char* text)
{
	char* saved_position = Mp;
	Mp = text;
	const int node = get_sexp_main();
	Mp = saved_position;
	return node;
}

// is-in-mission looks for a ship and then for a wing with the name, so it reads its argument twice
TEST(SexpContainerText, an_operator_call_takes_one_entry_from_a_list)
{
	init_sexp();
	const int saved_game_mode = Game_mode;
	Game_mode |= GM_IN_MISSION;		// containers can be changed during a mission

	set_list("names", {"Alpha", "Beta", "Gamma"});

	char text[] = "( is-in-mission &names& ( \"Remove_First\" ) )";
	const int node = parse_sexp(text);
	ASSERT_GE(node, 0);

	eval_sexp(node);
	EXPECT_EQ(get_sexp_container("names")->list_data.size(), 2u);

	// the next call takes the next entry
	eval_sexp(node);
	EXPECT_EQ(get_sexp_container("names")->list_data.size(), 1u);

	// no operator may return from eval_sexp() without ending its call
	EXPECT_EQ(get_current_sexp_call(), 0u);
	run_sexp("( get-supernova-stage )");
	EXPECT_EQ(get_current_sexp_call(), 0u);

	free_sexp2(node);
	Game_mode = saved_game_mode;
	init_sexp();
}

// the text from the container must not be stored with the index, or the index reads as 0 the next time
TEST(SexpContainerText, an_index_from_a_variable_can_change)
{
	init_sexp();
	set_list("numbers", {"10", "20", "30"});
	const int index = sexp_add_variable("0", "index", SEXP_VARIABLE_NUMBER);

	char text[] = "( string-to-int &numbers& ( \"At\" \"@index[0]\" ) )";
	const int node = parse_sexp(text);
	ASSERT_GE(node, 0);

	EXPECT_EQ(eval_sexp(node), 10);

	strcpy_s(Sexp_variables[index].text, "2");
	EXPECT_EQ(eval_sexp(node), 30);

	free_sexp2(node);
	init_sexp();
}
