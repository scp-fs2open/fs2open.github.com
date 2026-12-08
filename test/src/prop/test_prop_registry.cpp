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

} // namespace
