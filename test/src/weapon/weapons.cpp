
#include <gtest/gtest.h>

#include "util/FSTestFixture.h"
#include "util/test_util.h"

#include "localization/localize.h"
#include "math/curve.h"
#include "weapon/weapon.h"

extern SCP_vector<SCP_string> Delayed_SSM_names;
extern SCP_vector<SCP_string> Delayed_SSM_indices;

static void expect_init_warning(const char* fragment)
{
	try {
		weapon_init();
		FAIL() << "weapon_init() did not warn";
	} catch (const os::dialogs::WarningException& e) {
		EXPECT_NE(SCP_string(e.what()).find(fragment), SCP_string::npos) << "warning was: " << e.what();
	}
}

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
		Weapon_info.clear();
		// a test that sets it may throw before it can reset it
		Lcl_gr = 0;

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

TEST_F(WeaponsParseTest, template_applies_to_new_weapon) {
	weapon_init();

	EXPECT_LT(weapon_info_lookup("Base Laser"), 0);

	int derived = weapon_info_lookup("Derived Laser");
	ASSERT_GE(derived, 0);
	EXPECT_EQ(Weapon_info[derived].damage, 9.0f);
	EXPECT_EQ(Weapon_info[derived].max_speed, 500.0f);
	EXPECT_STREQ(Weapon_info[derived].title, "Base");
	EXPECT_EQ(Weapon_info[derived].subtype, WP_LASER);

	int plain = weapon_info_lookup("Plain Laser");
	ASSERT_GE(plain, 0);
	EXPECT_EQ(Weapon_info[plain].damage, 7.0f);
	EXPECT_STREQ(Weapon_info[plain].name, "Plain Laser");
}

TEST_F(WeaponsParseTest, template_of_template) {
	weapon_init();

	int leaf = weapon_info_lookup("Leaf");
	ASSERT_GE(leaf, 0);
	EXPECT_EQ(Weapon_info[leaf].max_speed, 321.0f);
	EXPECT_EQ(Weapon_info[leaf].damage, 3.0f);
	EXPECT_LT(weapon_info_lookup("Root"), 0);
	EXPECT_LT(weapon_info_lookup("Branch"), 0);
}

TEST_F(WeaponsParseTest, weapon_as_template) {
	weapon_init();

	int alpha = weapon_info_lookup("Alpha");
	int beta = weapon_info_lookup("Beta");
	ASSERT_GE(alpha, 0);
	ASSERT_GE(beta, 0);
	EXPECT_EQ(Weapon_info[beta].max_speed, 640.0f);
	EXPECT_EQ(Weapon_info[beta].damage, 2.0f);
	EXPECT_EQ(Weapon_info[alpha].damage, 4.0f);
	EXPECT_STREQ(Weapon_info[beta].name, "Beta");
}

TEST_F(WeaponsParseTest, secondary_from_untyped_template_detonates_on_expiration) {
	weapon_init();

	int derived = weapon_info_lookup("Derived Missile");
	ASSERT_GE(derived, 0);
	EXPECT_EQ(Weapon_info[derived].subtype, WP_MISSILE);
	EXPECT_TRUE(Weapon_info[derived].wi_flags[Weapon::Info_Flags::Detonate_on_expiration]);
}

TEST_F(WeaponsParseTest, template_display_name_rebuilt) {
	weapon_init();

	int derived = weapon_info_lookup("Derived#Laser");
	ASSERT_GE(derived, 0);
	EXPECT_TRUE(Weapon_info[derived].has_display_name());
	EXPECT_EQ(Weapon_info[derived].display_name, "Derived");
}

TEST_F(WeaponsParseTest, missing_template_warns) {
	DEBUG_TEST();

	expect_init_warning("Unable to find weapon template 'No Such Template'");
}

TEST_F(WeaponsParseTest, template_self_reference_warns) {
	DEBUG_TEST();

	expect_init_warning("requested itself as a template");
}

TEST_F(WeaponsParseTest, template_with_nocreate_warns) {
	DEBUG_TEST();

	expect_init_warning("+nocreate flag used on weapon template 'Base Laser'");
}

TEST_F(WeaponsParseTest, template_on_existing_weapon_warns) {
	for (int attempt = 0; attempt < 2; ++attempt) {
		expect_init_warning("Template 'Base Laser' replaces the whole existing entry");

		int alpha = weapon_info_lookup("Alpha");
		ASSERT_GE(alpha, 0);
		EXPECT_EQ(Weapon_info[alpha].damage, 7.0f);
		EXPECT_EQ(Weapon_info[alpha].max_speed, 500.0f);
		EXPECT_EQ(std::find(Delayed_SSM_names.begin(), Delayed_SSM_names.end(), "Alpha"), Delayed_SSM_names.end());
		weapon_close();
	}
}

TEST_F(WeaponsParseTest, weapon_as_template_on_existing_weapon) {
	int warnings = Global_warning_count;
	EXPECT_NO_THROW(weapon_init());
	EXPECT_EQ(Global_warning_count, warnings);

	int alpha = weapon_info_lookup("Alpha");
	int gamma = weapon_info_lookup("Gamma");
	ASSERT_GE(alpha, 0);
	ASSERT_GE(gamma, 0);
	EXPECT_EQ(Weapon_info[gamma].damage, 4.0f);
	EXPECT_EQ(Weapon_info[gamma].max_speed, 640.0f);
	EXPECT_STREQ(Weapon_info[gamma].name, "Gamma");
	EXPECT_EQ(Weapon_info[alpha].damage, 4.0f);
}

TEST_F(WeaponsParseTest, template_free_flight_time_kept) {
	weapon_init();

	int d = weapon_info_lookup("Seeker Derived");
	ASSERT_GE(d, 0);
	EXPECT_TRUE(Weapon_info[d].is_homing());
	EXPECT_EQ(Weapon_info[d].free_flight_time, 0.3f);
}

TEST_F(WeaponsParseTest, untyped_template_free_flight_warns) {
#ifndef NDEBUG
	expect_init_warning("sets no $Free Flight Time:; keeping 0.00 from the template");
#else
	weapon_init();

	int p = weapon_info_lookup("Seeker Primary");
	int s = weapon_info_lookup("Seeker Secondary");
	ASSERT_GE(p, 0);
	ASSERT_GE(s, 0);
	EXPECT_EQ(Weapon_info[p].free_flight_time, 0.0f);
	EXPECT_EQ(Weapon_info[s].free_flight_time, 0.0f);
#endif
}

TEST_F(WeaponsParseTest, template_laser_color_kept) {
	weapon_init();

	int d = weapon_info_lookup("Tinted Derived");
	ASSERT_GE(d, 0);
	EXPECT_EQ(Weapon_info[d].laser_color_2.red, 0);
	EXPECT_EQ(Weapon_info[d].laser_color_2.blue, 255);
}

TEST_F(WeaponsParseTest, template_ssm_copied) {
	weapon_init();

	auto listed = [](const char* n) {
		return std::find(Delayed_SSM_names.begin(), Delayed_SSM_names.end(), n) != Delayed_SSM_names.end();
	};
	EXPECT_TRUE(listed("Artillery Derived"));
	EXPECT_FALSE(listed("Artillery Base"));
	EXPECT_FALSE(listed("$Template:Artillery Base"));
}

TEST_F(WeaponsParseTest, removed_weapon_drops_ssm) {
	weapon_init();

	EXPECT_LT(weapon_info_lookup("Doomed Artillery"), 0);
	ASSERT_EQ(std::find(Delayed_SSM_names.begin(), Delayed_SSM_names.end(), "Doomed Artillery"),
		Delayed_SSM_names.end());
	EXPECT_NO_THROW(validate_SSM_entries());
}

TEST_F(WeaponsParseTest, template_proximity_lists_follow_name) {
	DEBUG_TEST();

	weapon_init();

	try {
		weapon_post_ship_init();
		FAIL() << "no warning: the proximity list was lost";
	} catch (const os::dialogs::AssertException& e) {
		FAIL() << "garbage index: " << e.what();
	} catch (const os::dialogs::WarningException& e) {
		EXPECT_NE(SCP_string(e.what()).find("Weapon 'Flak Derived': +Proximity Type entry 'fighter' not found"), SCP_string::npos) << e.what();
	}
}

TEST_F(WeaponsParseTest, template_same_name_as_weapon_keeps_ssm) {
	weapon_init();

	EXPECT_NE(std::find(Delayed_SSM_names.begin(), Delayed_SSM_names.end(), "Trebuchet"), Delayed_SSM_names.end());
#ifndef NDEBUG
	try {
		validate_SSM_entries();
		FAIL() << "validate_SSM_entries saw no entry for Trebuchet";
	} catch (const os::dialogs::WarningException& e) {
		EXPECT_NE(SCP_string(e.what()).find("SSM entry 'Trebuchet Strike' in specification for Trebuchet"), SCP_string::npos) << e.what();
	}
#endif
}

TEST_F(WeaponsParseTest, template_with_remove_warns) {
	DEBUG_TEST();

	expect_init_warning("+remove flag used on weapon template 'Doomed'");
}

TEST_F(WeaponsParseTest, template_display_name_inherited) {
	weapon_init();

	int d = weapon_info_lookup("Derived#Laser");
	ASSERT_GE(d, 0);
	EXPECT_EQ(Weapon_info[d].display_name, "Shown");
}

TEST_F(WeaponsParseTest, template_hashed_name_not_inherited) {
	weapon_init();

	int d = weapon_info_lookup("Subach#Mk2");
	ASSERT_GE(d, 0);
	EXPECT_EQ(Weapon_info[d].display_name, "Subach");
}

TEST_F(WeaponsParseTest, template_german_display_name_not_inherited) {
	Lcl_gr = 1;
	weapon_init();

	int d = weapon_info_lookup("Derived Laser");
	ASSERT_GE(d, 0);
	EXPECT_TRUE(Weapon_info[d].has_display_name());
	EXPECT_EQ(Weapon_info[d].display_name, "Derived Laser");
}

TEST_F(WeaponsParseTest, weapon_as_template_self_warns) {
	DEBUG_TEST();

	expect_init_warning("Weapon 'Foo' requested itself as a template");
}

TEST_F(WeaponsParseTest, template_with_weapon_as_template_warns) {
#ifndef NDEBUG
	expect_init_warning("'+Use Weapon as Template:' is not supported on weapon template 'Base Laser'");
#else
	weapon_init();

	EXPECT_GE(weapon_info_lookup("Survivor"), 0);
#endif
}

TEST_F(WeaponsParseTest, untyped_template_keeps_ballistic) {
	weapon_init();

	int d = weapon_info_lookup("Gun Derived");
	ASSERT_GE(d, 0);
	EXPECT_TRUE(Weapon_info[d].wi_flags[Weapon::Info_Flags::Ballistic]);
	EXPECT_EQ(Weapon_info[d].rearm_rate, 1.0f / 50.0f);
}

TEST_F(WeaponsParseTest, untyped_template_ballistic_rearm_warns) {
	DEBUG_TEST();

	expect_init_warning("Ballistic primary Gun Derived was built from a template with no $Subtype: and sets no $Rearm Rate; keeping 1.00");
}

TEST_F(WeaponsParseTest, template_substitution_follows_name) {
	weapon_init();

	int d = weapon_info_lookup("Sub Derived");
	int other = weapon_info_lookup("Sub Other");
	ASSERT_GE(d, 0);
	ASSERT_GE(other, 0);
	ASSERT_EQ(Weapon_info[d].num_substitution_patterns, 2u);
	EXPECT_EQ(Weapon_info[d].weapon_substitution_pattern[0], d);
	EXPECT_EQ(Weapon_info[d].weapon_substitution_pattern[1], other);
}

TEST_F(WeaponsParseTest, template_ssm_numeric_override) {
	weapon_init();

	auto listed = [](const SCP_vector<SCP_string>& v, const char* n) { return std::find(v.begin(), v.end(), n) != v.end(); };
	EXPECT_FALSE(listed(Delayed_SSM_names, "Artillery Numeric"));
	EXPECT_TRUE(listed(Delayed_SSM_indices, "Artillery Numeric"));
}

TEST_F(WeaponsParseTest, both_template_directives_warn) {
	DEBUG_TEST();

	expect_init_warning("ignoring '+Use Weapon as Template:'");
}

TEST_F(WeaponsParseTest, duplicate_template_warns) {
	DEBUG_TEST();

	expect_init_warning("Weapon template Twin already exists");
}

TEST_F(WeaponsParseTest, nocreate_with_template_warns) {
	DEBUG_TEST();

	expect_init_warning("Both '+nocreate' and a template were specified for weapon 'Ghost'");
}

TEST_F(WeaponsParseTest, missing_weapon_as_template_warns) {
	DEBUG_TEST();

	expect_init_warning("Unable to find weapon 'Nope' requested as a template by weapon 'Orphan'");
}

TEST_F(WeaponsParseTest, untyped_template_reloaded_per_batch_by_section) {
	weapon_init();

	int p = weapon_info_lookup("Any Primary");
	int s = weapon_info_lookup("Any Secondary");
	ASSERT_GE(p, 0);
	ASSERT_GE(s, 0);
	EXPECT_EQ(Weapon_info[p].reloaded_per_batch, 100);
	EXPECT_EQ(Weapon_info[s].reloaded_per_batch, 4);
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
	void SetUp() override
	{
		Weapon_info.clear();
	}
	void TearDown() override
	{
		Weapon_info.clear();
	}

	static int add_weapon(float lifetime)
	{
		Weapon_info.emplace_back();
		auto& wi = Weapon_info.back();
		wi.lifetime = lifetime;
		return static_cast<int>(Weapon_info.size()) - 1;
	}

	static void add_spawn(int spawner, int spawned, int count, float interval = -1.0f)
	{
		auto& wi = Weapon_info[spawner];
		wi.wi_flags.set(Weapon::Info_Flags::Spawn);
		auto& spawn = wi.spawn_info[wi.num_spawn_weapons_defined++];
		spawn.spawn_wep_index = static_cast<short>(spawned);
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
	// the same short-lived parent without the mine flag would stop after (120 + 2000) / 500 + 1 = 5 batches
	const int parent = add_weapon(0.1f);
	Weapon_info[parent].wi_flags.set(Weapon::Info_Flags::Mine);
	const int child = add_weapon(1.0f);
	add_spawn(parent, child, 1, 0.5f);
	const int short_parent = add_weapon(0.1f);
	add_spawn(short_parent, child, 1, 0.5f);

	compute_spawn_signature_spans();

	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_batch_capacity, 7);
	EXPECT_EQ(Weapon_info[short_parent].spawn_info[0].spawn_batch_capacity, 5);
	EXPECT_FALSE(Weapon_info[parent].spawn_signatures_capped);
}

TEST_F(SpawnSignatureLayoutTest, a_child_lives_longer_by_its_variation_factor_and_a_homing_lock)
{
	const int parent = add_weapon(60.0f);
	const int child = add_weapon(5.0f);
	add_spawn(parent, child, 1, 0.5f);
	const int homing_parent = add_weapon(60.0f);
	const int homing_child = add_weapon(5.0f);
	Weapon_info[homing_child].wi_flags.set(Weapon::Info_Flags::Homing_aspect);
	add_spawn(homing_parent, homing_child, 1, 0.5f);

	compute_spawn_signature_spans();

	// 5 s * 1.2 = 6000 ms -> 17 batches (15 without the factor); a homing lock adds another 1.2: 7200 ms -> 19
	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_batch_capacity, 17);
	EXPECT_EQ(Weapon_info[homing_parent].spawn_info[0].spawn_batch_capacity, 19);
}

TEST_F(SpawnSignatureLayoutTest, a_childs_own_children_extend_the_ring)
{
	const int parent = add_weapon(60.0f);
	const int child = add_weapon(1.0f);
	const int grandchild = add_weapon(2.0f);
	add_spawn(parent, child, 1, 0.5f);
	add_spawn(child, grandchild, 2);

	compute_spawn_signature_spans();

	// child 1200 ms + grandchild 2400 ms = 3600 ms; (3600 + 2000) / 500 + 1 = 12
	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_batch_capacity, 12);
	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_slot_width, 3);
}

TEST_F(SpawnSignatureLayoutTest, a_local_ssm_child_uses_the_parents_life)
{
	const int parent = add_weapon(2.0f);
	const int child = add_weapon(1.0f);
	Weapon_info[child].wi_flags.set(Weapon::Info_Flags::Local_ssm);
	add_spawn(parent, child, 1, 0.5f);

	compute_spawn_signature_spans();

	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_batch_capacity, 9);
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

TEST_F(SpawnSignatureLayoutTest, piercing_alone_gets_no_pierce_regions)
{
	const int parent = add_weapon(5.0f);
	Weapon_info[parent].pierce_objects = true;
	const int child = add_weapon(1.0f);
	add_spawn(parent, child, 5);

	compute_spawn_signature_spans();

	EXPECT_EQ(Weapon_info[parent].spawn_pierce_regions, 0);
	EXPECT_EQ(Weapon_info[parent].spawn_signature_span, 5);
}

TEST_F(SpawnSignatureLayoutTest, a_childs_slot_follows_its_entry_region_and_index)
{
	// two detonation entries (3 + 2 slots per region), piercing, and an interval entry of 2 children
	const int parent = add_weapon(60.0f);
	Weapon_info[parent].pierce_objects = true;
	Weapon_info[parent].spawn_children_on_pierce = true;
	const int child = add_weapon(1.0f);
	add_spawn(parent, child, 3);
	add_spawn(parent, child, 2);
	add_spawn(parent, child, 2, 0.5f);

	compute_spawn_signature_spans();

	const auto& wi = Weapon_info[parent];
	EXPECT_EQ(weapon_spawn_child_slot(wi, 0, 0, 2), 2);
	EXPECT_EQ(weapon_spawn_child_slot(wi, 1, 0, 0), 3);
	// pierce region 1 starts after the final detonation's 5 slots
	EXPECT_EQ(weapon_spawn_child_slot(wi, 1, 1, 1), 3 + 5 + 1);
	// the interval ring starts after the 5 detonation regions of 5 slots
	EXPECT_EQ(weapon_spawn_child_slot(wi, 2, 0, 0), 25);
	EXPECT_EQ(weapon_spawn_child_slot(wi, 2, 3, 1), 25 + 3 * 2 + 1);
}

TEST_F(SpawnSignatureLayoutTest, a_wide_child_spaces_out_its_siblings_slots)
{
	const int parent = add_weapon(5.0f);
	const int child = add_weapon(2.0f);
	const int grandchild = add_weapon(1.0f);
	add_spawn(parent, child, 2);
	add_spawn(child, grandchild, 2);

	compute_spawn_signature_spans();

	// each child holds itself and its own 2 children
	EXPECT_EQ(weapon_spawn_child_slot(Weapon_info[parent], 0, 0, 1), 3);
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

TEST_F(SpawnSignatureLayoutTest, detonation_entries_that_overflow_only_together_are_capped)
{
	const int parent = add_weapon(5.0f);
	const int child = add_weapon(1.0f);
	add_spawn(parent, child, 600);
	add_spawn(parent, child, 600);

	compute_spawn_signature_spans();

	EXPECT_TRUE(Weapon_info[parent].spawn_signatures_capped);
	EXPECT_EQ(Weapon_info[parent].spawn_signature_span, 1024);
}

TEST_F(SpawnSignatureLayoutTest, a_capped_child_caps_its_parent)
{
	// the child spawns itself, so it is short of signatures with a span of 3; the parent alone would fit easily
	const int parent = add_weapon(5.0f);
	const int child = add_weapon(1.0f);
	add_spawn(parent, child, 1);
	add_spawn(child, child, 3);

	compute_spawn_signature_spans();

	EXPECT_TRUE(Weapon_info[child].spawn_signatures_capped);
	EXPECT_EQ(Weapon_info[parent].spawn_signature_span, 4);
	EXPECT_TRUE(Weapon_info[parent].spawn_signatures_capped);
}

TEST_F(SpawnSignatureLayoutTest, a_negative_variation_factor_counts_by_its_size)
{
	const int parent = add_weapon(60.0f);
	const int child = add_weapon(5.0f);
	Weapon_info[child].lifetime_variation_factor_when_child = -0.2f;
	add_spawn(parent, child, 1, 0.5f);

	compute_spawn_signature_spans();

	EXPECT_EQ(Weapon_info[parent].spawn_info[0].spawn_batch_capacity, 17);
}

TEST_F(SpawnSignatureLayoutTest, a_rate_curve_is_sized_from_lifetimes_and_capped)
{
	Curves.emplace_back(Curve("SpawnSignatureLayoutTestRate"));
	const int curve = static_cast<int>(Curves.size()) - 1;

	const int sped_up = add_weapon(60.0f);
	const int child = add_weapon(1.0f);
	add_spawn(sped_up, child, 1, 0.5f);
	Weapon_info[sped_up].weapon_curves.add_curve("Age", weapon_info::WeaponCurveOutputs::SPAWN_RATE_MULT, modular_curves_entry{curve});

	compute_spawn_signature_spans();
	Curves.pop_back();

	EXPECT_EQ(Weapon_info[sped_up].spawn_info[0].spawn_batch_capacity, 7);
	EXPECT_TRUE(Weapon_info[sped_up].spawn_signatures_capped);
}

TEST_F(SpawnSignatureLayoutTest, a_parent_with_a_life_curve_is_sized_from_its_lifetime_only_when_its_children_have_no_limit)
{
	const int parent = add_weapon(10.0f);
	Weapon_info[parent].weapon_launch_curves.add_curve("Distance to Target", weapon_info::WeaponLaunchCurveOutputs::LIFE_MULT, modular_curves_entry{0});
	const int mine = add_weapon(1.0f);
	Weapon_info[mine].wi_flags.set(Weapon::Info_Flags::Mine);
	const int streak = add_weapon(20.0f);
	add_spawn(parent, mine, 1, 0.5f);
	add_spawn(parent, streak, 1, 0.5f);

	compute_spawn_signature_spans();

	const auto& wi = Weapon_info[parent];
	// the mines take the parent's 10 s * 1.2: (12000 + 2000) / 500 + 1 = 29; the streaks keep their own 20 s * 1.2
	EXPECT_EQ(wi.spawn_info[0].spawn_batch_capacity, 29);
	EXPECT_EQ(wi.spawn_info[1].spawn_batch_capacity, 53);
	EXPECT_TRUE(wi.spawn_signatures_capped);
}

TEST_F(SpawnSignatureLayoutTest, unbounded_rings_share_what_bounded_rings_leave_whatever_the_table_order)
{
	const int parent = add_weapon(1.0f);
	Weapon_info[parent].wi_flags.set(Weapon::Info_Flags::Mine);
	const int mine = add_weapon(1.0f);
	Weapon_info[mine].wi_flags.set(Weapon::Info_Flags::Mine);
	const int bolt = add_weapon(1.0f);
	add_spawn(parent, mine, 2, 0.5f);
	add_spawn(parent, bolt, 2, 0.5f);
	add_spawn(parent, mine, 2, 0.5f);

	compute_spawn_signature_spans();

	const auto& wi = Weapon_info[parent];
	// the bolt lives (1000 + 2000) / 500 + 1 = 7 batches of 2; the mines split the rest: 1 + (1024 - 6 - 12) / 2 / 2
	EXPECT_EQ(wi.spawn_info[0].spawn_batch_capacity, 252);
	EXPECT_EQ(wi.spawn_info[0].spawn_slot_offset, 0);
	EXPECT_EQ(wi.spawn_info[1].spawn_batch_capacity, 7);
	EXPECT_EQ(wi.spawn_info[1].spawn_slot_offset, 504);
	EXPECT_EQ(wi.spawn_info[2].spawn_batch_capacity, 252);
	EXPECT_EQ(wi.spawn_info[2].spawn_slot_offset, 518);
	EXPECT_TRUE(wi.spawn_signatures_capped);
}

TEST_F(SpawnSignatureLayoutTest, an_over_budget_ring_and_an_unbounded_ring_split_the_budget)
{
	const int parent = add_weapon(1.0f);
	Weapon_info[parent].wi_flags.set(Weapon::Info_Flags::Mine);
	const int streak = add_weapon(197.9f);
	const int mine = add_weapon(1.0f);
	Weapon_info[mine].wi_flags.set(Weapon::Info_Flags::Mine);
	add_spawn(parent, streak, 1, 0.1f);
	add_spawn(parent, mine, 1, 0.1f);

	compute_spawn_signature_spans();

	// the streak needs (197900 + 2000) / 100 + 1 = 2000 batches and the mines have no limit, so they split 1024
	const auto& wi = Weapon_info[parent];
	EXPECT_EQ(wi.spawn_info[0].spawn_batch_capacity, 512);
	EXPECT_EQ(wi.spawn_info[1].spawn_batch_capacity, 512);
	EXPECT_EQ(wi.spawn_signature_span, 1024);
	EXPECT_TRUE(wi.spawn_signatures_capped);
}

TEST_F(SpawnSignatureLayoutTest, a_large_batch_and_a_small_ring_keep_inside_the_budget)
{
	const int parent = add_weapon(200.0f);
	const int bomblet = add_weapon(1.0f);
	const int spark = add_weapon(198.0f);
	const int dart = add_weapon(0.0f);
	add_spawn(parent, bomblet, 300, 5.0f);
	add_spawn(parent, spark, 1, 0.1f);
	add_spawn(parent, dart, 1, 2.0f);

	compute_spawn_signature_spans();

	const auto& wi = Weapon_info[parent];
	// the bomblets need one batch of 300, the darts (0 + 2000) / 2000 + 1 = 2 of 1, and the sparks get the rest
	EXPECT_EQ(wi.spawn_info[0].spawn_batch_capacity, 1);
	EXPECT_EQ(wi.spawn_info[2].spawn_batch_capacity, 2);
	EXPECT_EQ(wi.spawn_info[1].spawn_batch_capacity, 1024 - 300 - 2);
	for (int i = 0; i < 3; i++)
	{
		const auto& spawn = wi.spawn_info[i];
		EXPECT_LE(spawn.spawn_slot_offset + spawn.spawn_batch_capacity * spawn.spawn_batch_slots, 1024);
	}
	EXPECT_TRUE(wi.spawn_signatures_capped);
}

TEST_F(SpawnSignatureLayoutTest, bounded_rings_too_big_for_the_budget_share_it_equally)
{
	const int parent = add_weapon(60.0f);
	const int missile = add_weapon(30.0f);
	for (int i = 0; i < 4; i++)
	{
		add_spawn(parent, missile, 1, 0.1f);
	}

	compute_spawn_signature_spans();

	// each ring needs (30000 + 2000) / 100 + 1 = 321 slots, 1284 in all; each gets a quarter of 1024
	const auto& wi = Weapon_info[parent];
	for (int i = 0; i < 4; i++)
	{
		EXPECT_EQ(wi.spawn_info[i].spawn_batch_capacity, 256);
		EXPECT_EQ(wi.spawn_info[i].spawn_slot_offset, 256 * i);
	}
	EXPECT_EQ(wi.spawn_signature_span, 1024);
	EXPECT_TRUE(wi.spawn_signatures_capped);
}

TEST_F(SpawnSignatureLayoutTest, a_weapon_that_spawns_itself_gets_a_finite_layout)
{
	const int self = add_weapon(5.0f);
	add_spawn(self, self, 3);

	compute_spawn_signature_spans();

	EXPECT_EQ(Weapon_info[self].spawn_signature_span, 3);
	EXPECT_TRUE(Weapon_info[self].spawn_signatures_capped);
}
