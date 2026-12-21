
#include <gtest/gtest.h>

#include "util/FSTestFixture.h"
#include "util/test_util.h"

#include "weapon/weapon.h"

class WeaponsParseTest : public test::FSTestFixture {
 public:
	WeaponsParseTest() : test::FSTestFixture(INIT_CFILE) {
		pushModDir("weapon");
	}

 protected:
	void SetUp() override {
		test::FSTestFixture::SetUp();
	}
	void TearDown() override {
		weapon_close();

		test::FSTestFixture::TearDown();
	}
};

TEST_F(WeaponsParseTest, description_line_too_long) {
	DEBUG_TEST();

	ASSERT_THROW(weapon_init(), os::dialogs::WarningException);
}

TEST_F(WeaponsParseTest, description_too_many_lines) {
	DEBUG_TEST();

	ASSERT_THROW(weapon_init(), os::dialogs::WarningException);
}

TEST(WeaponInfoCloneTest, copies_members) {
	weapon_info src;
	strcpy_s(src.name, "Template Laser");
	src.display_name = "Shown Name";
	src.desc = "a description";
	src.failure_sub_name = "Sub Weapon";
	src.detail_distance[2] = 1234;
	strcpy_s(src.weapon_substitution_pattern_names[1], "Other Laser");
	src.spawn_info[1].spawn_count = 7;
	src.damage = 42.5f;
	src.wi_flags.set(Weapon::Info_Flags::Homing_heat);
	src.proximity_iff = {1, 3};
	src.b_info.beam_iff_miss_factor[2] = {{0.1f, 0.2f, 0.3f, 0.4f, 0.5f}};
	src.b_info.t5info.burst_rot_pattern = {0.25f};
	src.custom_data["key"] = "value";

	weapon_info dest;
	dest.clone(src);

	EXPECT_STREQ(dest.name, "Template Laser");
	EXPECT_EQ(dest.display_name, "Shown Name");
	EXPECT_EQ(dest.desc, "a description");
	EXPECT_EQ(dest.failure_sub_name, "Sub Weapon");
	EXPECT_EQ(dest.detail_distance[2], 1234);
	EXPECT_STREQ(dest.weapon_substitution_pattern_names[1], "Other Laser");
	EXPECT_EQ(dest.spawn_info[1].spawn_count, 7);
	EXPECT_EQ(dest.damage, 42.5f);
	EXPECT_TRUE(dest.wi_flags[Weapon::Info_Flags::Homing_heat]);
	EXPECT_EQ(dest.proximity_iff, src.proximity_iff);
	EXPECT_EQ(dest.b_info.beam_iff_miss_factor, src.b_info.beam_iff_miss_factor);
	EXPECT_EQ(dest.b_info.t5info.burst_rot_pattern, src.b_info.t5info.burst_rot_pattern);
	EXPECT_EQ(dest.custom_data, src.custom_data);
}

// The signature layout has to come out the same on every machine, and later spawn features will change it.
class SpawnSignatureLayoutTest : public ::testing::Test {
 protected:
	void SetUp() override { Weapon_info.clear(); }
	void TearDown() override { Weapon_info.clear(); }

	static int add_weapon(float lifetime)
	{
		Weapon_info.emplace_back();
		auto& wi = Weapon_info.back();
		wi.lifetime = lifetime;
		return static_cast<int>(Weapon_info.size()) - 1;
	}

	static void add_spawn(int parent, int child, int count, float interval = -1.0f)
	{
		auto& wi = Weapon_info[parent];
		wi.wi_flags.set(Weapon::Info_Flags::Spawn);
		auto& spawn = wi.spawn_info[wi.num_spawn_weapons_defined++];
		spawn.spawn_wep_index = static_cast<short>(child);
		spawn.spawn_count = static_cast<short>(count);
		spawn.spawn_interval = interval;
	}
};

TEST_F(SpawnSignatureLayoutTest, detonation_children_follow_the_parent)
{
	const int parent = add_weapon(5.0f);
	const int child = add_weapon(2.0f);
	add_spawn(parent, child, 15);

	compute_spawn_signature_spans();

	EXPECT_EQ(Weapon_info[parent].spawn_signature_span, 15);
	EXPECT_EQ(Weapon_info[parent].spawn_detonation_slots, 15);
	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_slot_offset, 0);
	EXPECT_FALSE(Weapon_info[parent].spawn_signatures_capped);
	EXPECT_EQ(Weapon_info[child].spawn_signature_span, 0);
}

TEST_F(SpawnSignatureLayoutTest, interval_ring_comes_from_the_shorter_life)
{
	const int parent = add_weapon(10.0f);
	const int child = add_weapon(1.0f);
	add_spawn(parent, child, 3);
	add_spawn(parent, child, 2, 0.5f);

	compute_spawn_signature_spans();

	// child: 1 s * 1.2 = 1200 ms; (1200 + 2000) / 500 + 1 = 7 batches, fewer than the parent's 29
	const auto& interval = Weapon_info[parent].spawn_info[1];
	EXPECT_EQ(interval.spawn_batch_capacity, 7);
	EXPECT_EQ(interval.spawn_slot_offset, 3);
	EXPECT_EQ(Weapon_info[parent].spawn_signature_span, 3 + 7 * 2);
}

TEST_F(SpawnSignatureLayoutTest, a_mine_parent_uses_its_childrens_life)
{
	const int parent = add_weapon(1.0f);
	Weapon_info[parent].wi_flags.set(Weapon::Info_Flags::Mine);
	const int child = add_weapon(1.0f);
	add_spawn(parent, child, 1, 0.5f);

	compute_spawn_signature_spans();

	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_batch_capacity, 7);
	EXPECT_FALSE(Weapon_info[parent].spawn_signatures_capped);
}

TEST_F(SpawnSignatureLayoutTest, children_that_never_age_use_the_parents_life)
{
	const int parent = add_weapon(2.0f);
	const int child = add_weapon(1.0f);
	Weapon_info[child].wi_flags.set(Weapon::Info_Flags::Mine);
	add_spawn(parent, child, 1, 0.5f);

	compute_spawn_signature_spans();

	// parent: 2 s * 1.2 = 2400 ms; (2400 + 2000) / 500 + 1 = 9 batches
	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_batch_capacity, 9);
	EXPECT_FALSE(Weapon_info[parent].spawn_signatures_capped);
}

TEST_F(SpawnSignatureLayoutTest, nothing_bounding_either_life_fills_the_reservation_and_is_capped)
{
	const int parent = add_weapon(1.0f);
	Weapon_info[parent].wi_flags.set(Weapon::Info_Flags::Mine);
	const int child = add_weapon(1.0f);
	Weapon_info[child].wi_flags.set(Weapon::Info_Flags::Mine);
	add_spawn(parent, child, 4, 0.5f);

	compute_spawn_signature_spans();

	EXPECT_TRUE(Weapon_info[parent].spawn_signatures_capped);
	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_batch_capacity, 1024 / 4);
	EXPECT_EQ(Weapon_info[parent].spawn_signature_span, 1024);
}

TEST_F(SpawnSignatureLayoutTest, a_spawning_child_or_failure_substitute_widens_its_slot)
{
	const int parent = add_weapon(5.0f);
	const int child = add_weapon(2.0f);
	const int grandchild = add_weapon(1.0f);
	const int substitute = add_weapon(2.0f);
	add_spawn(parent, child, 3);
	add_spawn(child, grandchild, 4);
	add_spawn(substitute, grandchild, 10);
	Weapon_info[child].failure_sub = substitute;

	compute_spawn_signature_spans();

	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_slot_width, 11);
	EXPECT_EQ(Weapon_info[parent].spawn_signature_span, 33);
}

TEST_F(SpawnSignatureLayoutTest, pierce_spawns_get_their_own_regions_after_the_final_detonation)
{
	const int parent = add_weapon(5.0f);
	Weapon_info[parent].pierce_objects = true;
	Weapon_info[parent].spawn_children_on_pierce = true;
	const int child = add_weapon(1.0f);
	add_spawn(parent, child, 5);

	compute_spawn_signature_spans();

	EXPECT_EQ(Weapon_info[parent].spawn_pierce_regions, 4);
	EXPECT_EQ(Weapon_info[parent].spawn_signature_span, 5 * (1 + 4));
}

TEST_F(SpawnSignatureLayoutTest, a_reservation_past_the_limit_is_capped)
{
	const int parent = add_weapon(5.0f);
	const int child = add_weapon(1.0f);
	const int grandchild = add_weapon(1.0f);
	add_spawn(parent, child, 100);
	add_spawn(child, grandchild, 20);

	compute_spawn_signature_spans();

	EXPECT_TRUE(Weapon_info[parent].spawn_signatures_capped);
	EXPECT_EQ(Weapon_info[parent].spawn_signature_span, 1024);
}

TEST_F(SpawnSignatureLayoutTest, a_weapon_that_spawns_itself_gets_a_finite_layout)
{
	const int self = add_weapon(5.0f);
	add_spawn(self, self, 3);

	compute_spawn_signature_spans();

	EXPECT_EQ(Weapon_info[self].spawn_signature_span, 3);
}
