#include "hud/hudets.h"
#include "mission/missionparse.h"
#include "object/object.h"
#include "particle/ParticleManager.h"
#include "ship/ship.h"
#include "util/FSTestFixture.h"
#include "utils/finally.h"

#include <tuple>
#include <utility>

class DefaultEtsTest : public test::FSTestFixture {
  public:
	DefaultEtsTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS) {}
};

TEST_F(DefaultEtsTest, unpowered_engines_keep_their_forward_speed_limit)
{
	particle::ParticleManager::init();
	auto saved_classes = std::move(Ship_info);
	auto saved_profiles = std::move(Ai_profiles);
	const int saved_profile_index = The_mission.ai_profile_index;
	auto& shipp = Ships[0];
	const int saved_class_index = shipp.ship_info_index;
	const auto saved_rates =
		std::make_tuple(shipp.shield_recharge_index, shipp.weapon_recharge_index, shipp.engine_recharge_index);
	auto restore = util::finally([&] {
		std::tie(shipp.shield_recharge_index, shipp.weapon_recharge_index, shipp.engine_recharge_index) = saved_rates;
		shipp.ship_info_index = saved_class_index;
		The_mission.ai_profile_index = saved_profile_index;
		Ship_info = std::move(saved_classes);
		Ai_profiles = std::move(saved_profiles);
		particle::ParticleManager::shutdown();
	});

	Ai_profiles.emplace_back();
	The_mission.ai_profile_index = 0;
	auto& ship_class = Ship_info.emplace_back();
	ship_class.power_output = 0.0f;
	ship_class.max_speed = 100.0f;
	ship_class.max_overclocked_speed = 0.0f;
	ship_class.max_weapon_reserve = 0.0f;
	shipp.ship_info_index = 0;
	shipp.shield_recharge_index = INTIAL_SHIELD_RECHARGE_INDEX;
	shipp.weapon_recharge_index = INTIAL_WEAPON_RECHARGE_INDEX;
	shipp.engine_recharge_index = INTIAL_ENGINE_RECHARGE_INDEX;

	object obj;
	obj.type = OBJ_SHIP;
	obj.instance = 0;
	obj.flags.set(Object::Object_Flags::No_shields);
	obj.phys_info.max_vel.xyz.z = 73.0f;

	set_default_recharge_rates(&obj);

	EXPECT_EQ(ZERO_INDEX, shipp.shield_recharge_index);
	EXPECT_EQ(ZERO_INDEX, shipp.weapon_recharge_index);
	EXPECT_EQ(ALL_INDEX, shipp.engine_recharge_index);
	EXPECT_FLOAT_EQ(73.0f, obj.phys_info.max_vel.xyz.z);
}
