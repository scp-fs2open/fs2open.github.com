#include "prop/prop.h"

#include <gtest/gtest.h>

namespace {

class PropRegistryTest : public ::testing::Test {
  protected:
	void SetUp() override
	{
		props_level_init();
	}

	void TearDown() override
	{
		props_level_close();
		Fred_running = 0;
	}

	// the state prop_create leaves behind; prop_create itself needs a model file
	static int add_present_prop(const char* name, int objnum)
	{
		Props.emplace_back(prop());
		int propnum = static_cast<int>(Props.size()) - 1;
		strcpy_s(Props[propnum]->prop_name, name);
		Props[propnum]->objnum = objnum;

		int entry_index = prop_registry_get_index(name);
		if (entry_index < 0) {
			Prop_registry.emplace_back(name);
			entry_index = static_cast<int>(Prop_registry.size()) - 1;
			Prop_registry_map[name] = entry_index;
		}
		Prop_registry[entry_index].status = PropStatus::PRESENT;
		Prop_registry[entry_index].objnum = objnum;
		Prop_registry[entry_index].propnum = propnum;

		return propnum;
	}
};

// prop-vanish followed by prop-create in one frame: the old object is deleted at the end of the frame,
// after the new prop has taken over the name's registry entry
TEST_F(PropRegistryTest, cleanup_of_replaced_prop_leaves_new_prop_present)
{
	int old_prop = add_present_prop("Crate", 5);

	prop_cleanup(old_prop);
	EXPECT_EQ(prop_registry_get("Crate")->status, PropStatus::EXITED);
	EXPECT_EQ(prop_name_lookup("Crate"), -1);

	int new_prop = add_present_prop("Crate", 9);

	prop_cleanup(old_prop);
	EXPECT_EQ(prop_registry_get("Crate")->status, PropStatus::PRESENT);
	EXPECT_EQ(prop_registry_get("Crate")->objnum, 9);
	EXPECT_EQ(prop_name_lookup("Crate"), new_prop);
}

// when a mission names two props alike, the first keeps the name and the second is renamed to a generated one;
// that rename must not take the shared name's key away from the first
TEST_F(PropRegistryTest, rename_keeps_a_key_that_points_to_another_entry)
{
	Prop_registry.emplace_back("Crate");
	Prop_registry.emplace_back("Crate");
	Prop_registry_map["Crate"] = 0;

	prop_registry_rename(1, "Crate 1", true);

	EXPECT_EQ(prop_registry_get_index("Crate"), 0);
	EXPECT_EQ(prop_registry_get_index("Crate 1"), 1);
}

// a script that renames a prop to a present prop's name takes the name's key; removing the prop that lost its name
// must mark its own entry as exited and leave the renamed prop findable
TEST_F(PropRegistryTest, cleanup_after_rename_onto_present_name)
{
	int renamed = add_present_prop("Alpha", 3);
	int other = add_present_prop("Beta", 4);
	int other_entry = prop_registry_get_index("Beta");

	prop_registry_rename(prop_registry_get_index_of(renamed), "Beta", true);
	strcpy_s(Props[renamed]->prop_name, "Beta");
	EXPECT_EQ(prop_name_lookup("Beta"), renamed);

	prop_cleanup(other);
	EXPECT_EQ(Prop_registry[other_entry].status, PropStatus::EXITED);
	EXPECT_EQ(prop_name_lookup("Beta"), renamed);
}

// two props swapping names, as a script that swaps two objects' names does: each name ends up on the other prop
TEST_F(PropRegistryTest, swapped_names_resolve_to_the_swapped_props)
{
	int first = add_present_prop("Alpha", 3);
	int second = add_present_prop("Beta", 4);

	prop_registry_rename(prop_registry_get_index_of(first), "Beta", true);
	strcpy_s(Props[first]->prop_name, "Beta");
	prop_registry_rename(prop_registry_get_index_of(second), "Alpha", true);
	strcpy_s(Props[second]->prop_name, "Alpha");

	EXPECT_EQ(prop_name_lookup("Beta"), first);
	EXPECT_EQ(prop_name_lookup("Alpha"), second);
}

// a prop that takes another prop's name and then gives it up, by a second rename or by leaving, gives the name back
TEST_F(PropRegistryTest, released_name_returns_to_the_prop_called_by_it)
{
	int borrower = add_present_prop("Alpha", 3);
	int owner = add_present_prop("Beta", 4);

	prop_registry_rename(prop_registry_get_index_of(borrower), "Beta", true);
	strcpy_s(Props[borrower]->prop_name, "Beta");
	prop_registry_rename(prop_registry_get_index_of(borrower), "Alpha", true);
	strcpy_s(Props[borrower]->prop_name, "Alpha");
	EXPECT_EQ(prop_name_lookup("Beta"), owner);
	EXPECT_EQ(prop_name_lookup("Alpha"), borrower);

	prop_registry_rename(prop_registry_get_index_of(borrower), "Beta", true);
	strcpy_s(Props[borrower]->prop_name, "Beta");
	prop_cleanup(borrower);
	EXPECT_EQ(prop_name_lookup("Beta"), owner);
}

// a waiting mission prop gets its name back the same way, so it can still spawn under it
TEST_F(PropRegistryTest, released_name_returns_to_a_waiting_prop)
{
	int borrower = add_present_prop("Alpha", 3);
	Prop_registry.emplace_back("Gamma");
	int waiting_entry = static_cast<int>(Prop_registry.size()) - 1;
	Prop_registry[waiting_entry].status = PropStatus::NOT_YET_PRESENT;
	Prop_registry_map["Gamma"] = waiting_entry;

	prop_registry_rename(prop_registry_get_index_of(borrower), "Gamma", true);
	strcpy_s(Props[borrower]->prop_name, "Gamma");
	EXPECT_EQ(prop_registry_get_index("Gamma"), prop_registry_get_index_of(borrower));

	prop_registry_rename(prop_registry_get_index_of(borrower), "Alpha", true);
	strcpy_s(Props[borrower]->prop_name, "Alpha");
	EXPECT_EQ(prop_registry_get_index("Gamma"), waiting_entry);
}

// a present prop of that name gets a released name before a waiting one, and a name whose only other holder has left
// points back at it, so sexps still see that prop as gone
TEST_F(PropRegistryTest, released_name_prefers_present_then_waiting_then_exited)
{
	Prop_registry.emplace_back("Delta");
	int waiting_entry = static_cast<int>(Prop_registry.size()) - 1;
	Prop_registry[waiting_entry].status = PropStatus::NOT_YET_PRESENT;
	int owner = add_present_prop("Delta", 4);
	int borrower = add_present_prop("Alpha", 3);

	prop_registry_rename(prop_registry_get_index_of(borrower), "Delta", true);
	strcpy_s(Props[borrower]->prop_name, "Delta");
	prop_cleanup(borrower);
	EXPECT_EQ(prop_name_lookup("Delta"), owner);

	prop_cleanup(owner);
	EXPECT_EQ(prop_registry_get_index("Delta"), waiting_entry);

	Prop_registry[waiting_entry].status = PropStatus::EXITED;
	int second = add_present_prop("Epsilon", 5);
	prop_registry_rename(prop_registry_get_index_of(second), "Delta", true);
	prop_registry_rename(prop_registry_get_index_of(second), "Epsilon", true);
	auto delta = prop_registry_get("Delta");
	ASSERT_NE(delta, nullptr);
	EXPECT_EQ(delta->status, PropStatus::EXITED);
}

// sexps stop trusting their cached props only once a rename moves a name to another prop; a mission that names two
// props alike, whose second prop is renamed at load, keeps the cache
TEST_F(PropRegistryTest, only_a_moved_name_stops_sexps_trusting_their_cache)
{
	Prop_registry.emplace_back("Crate");
	Prop_registry.emplace_back("Crate");
	Prop_registry_map["Crate"] = 0;
	prop_registry_rename(1, "Crate 1", true);
	EXPECT_FALSE(Prop_registry_names_moved);

	int borrower = add_present_prop("Alpha", 3);
	prop_registry_rename(prop_registry_get_index_of(borrower), "Crate", true);
	EXPECT_TRUE(Prop_registry_names_moved);

	props_level_init();
	EXPECT_FALSE(Prop_registry_names_moved);
}

// in the editors a deleted prop is gone for good, so a released name must not go back to it: the error check would
// then accept a sexp naming a prop that does not exist
TEST_F(PropRegistryTest, editor_never_gives_a_name_back_to_a_deleted_prop)
{
	Fred_running = 1;
	int first = add_present_prop("Rock 0", 3);
	prop_cleanup(first);
	int second = add_present_prop("Rock 0", 4);
	prop_cleanup(second);
	EXPECT_EQ(prop_registry_get_index("Rock 0"), -1);
}

// when the first of two props named alike leaves while the second is still waiting, the name goes to the waiting one
// and sexps that found the first must stop trusting it
TEST_F(PropRegistryTest, name_given_to_a_waiting_duplicate_stops_sexps_trusting_their_cache)
{
	int first = add_present_prop("Crate", 3);
	Prop_registry.emplace_back("Crate");
	Prop_registry.back().status = PropStatus::NOT_YET_PRESENT;
	int waiting_entry = static_cast<int>(Prop_registry.size()) - 1;

	prop_cleanup(first);
	EXPECT_EQ(prop_registry_get_index("Crate"), waiting_entry);
	EXPECT_TRUE(Prop_registry_names_moved);
}

} // namespace
