//
//


#include <util/FSTestFixture.h>
#include <lighting/lighting.h>
#include <mod_table/mod_table.h>

class ModTableTest : public test::FSTestFixture {
 public:
	ModTableTest() : test::FSTestFixture(INIT_CFILE) {
		pushModDir("mod");
	}
};

TEST_F(ModTableTest, future_targeted_version) {
	ASSERT_THROW(mod_table_init(), os::dialogs::ErrorException);
}

TEST_F(ModTableTest, correct_targeted_version) {
	mod_table_init();
}

TEST_F(ModTableTest, mod_support_test) {
	mod_table_init();

	ASSERT_TRUE(mod_supports_version(3, 7, 0));
	ASSERT_FALSE(mod_supports_version(4, 0, 0));
}

TEST_F(ModTableTest, boost_local_lights_off) {
	mod_table_init();

	ASSERT_FALSE(Boost_deferred_local_lights);
	ASSERT_FLOAT_EQ(light_get_deferred_boost(Light_Type::Point), 1.0f);
}

TEST_F(ModTableTest, boost_local_lights_default) {
	mod_table_init();

	ASSERT_FLOAT_EQ(light_get_deferred_boost(Light_Type::Point), 2.0f);
	ASSERT_FLOAT_EQ(light_get_deferred_boost(Light_Type::Tube), 2.0f);
	ASSERT_FLOAT_EQ(light_get_deferred_boost(Light_Type::Cone), 2.0f);
	ASSERT_FLOAT_EQ(light_get_deferred_boost(Light_Type::Directional), 1.0f);
	ASSERT_FLOAT_EQ(light_get_deferred_boost(Light_Type::Ambient), 1.0f);
}
