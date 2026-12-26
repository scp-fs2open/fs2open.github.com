#include "object/object.h"
#include "particle/ParticleManager.h"
#include "ship/ship.h"
#include "util/FSTestFixture.h"

#include <gtest/gtest.h>

class EtsTransferTest : public test::FSTestFixture {
  public:
	EtsTransferTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS) {}

  protected:
	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		// ship classes create their default particle effects on construction
		particle::ParticleManager::init();

		Ship_info.emplace_back();
		Ship_info.back().max_weapon_reserve = 100.0f;
		Ship_info.back().shield_weap_speed = 1.0f;
		Ship_info.back().weap_shield_speed = 1.0f;

		_shipp = &Ships[0];
		_shipp->clear();
		_shipp->ship_info_index = static_cast<int>(Ship_info.size()) - 1;
		_shipp->ai_index = 0;
		_shipp->ship_max_shield_strength = 400.0f;
		_shipp->max_shield_recharge = 1.0f;
		_shipp->weapon_energy = 50.0f;

		_obj.type = OBJ_SHIP;
		_obj.instance = 0;
		_obj.shield_quadrant.assign(4, 50.0f);
	}

	void TearDown() override
	{
		_shipp->clear();
		Ship_info.pop_back();

		particle::ParticleManager::shutdown();
		test::FSTestFixture::TearDown();
	}

	ship* _shipp = nullptr;
	object _obj;
};

// A multiplayer server tells a client that its transfer key is included in the energy it sends, so the whole cost has to be
// taken before then.
TEST_F(EtsTransferTest, zero_time_takes_the_whole_cost_and_none_of_the_gain)
{
	_shipp->target_weapon_energy_delta = -20.0f;
	_shipp->target_shields_delta = 40.0f;
	ship_move_ets_transfer_buffers(_shipp, &_obj, 0.0f);
	EXPECT_FLOAT_EQ(_shipp->weapon_energy, 30.0f);
	EXPECT_FLOAT_EQ(_shipp->target_weapon_energy_delta, 0.0f);
	EXPECT_FLOAT_EQ(_obj.shield_quadrant[0], 50.0f);
	EXPECT_FLOAT_EQ(_shipp->target_shields_delta, 40.0f);

	_shipp->target_weapon_energy_delta = 20.0f;
	_shipp->target_shields_delta = -40.0f;
	ship_move_ets_transfer_buffers(_shipp, &_obj, 0.0f);
	EXPECT_FLOAT_EQ(_obj.shield_quadrant[0], 40.0f);
	EXPECT_FLOAT_EQ(_shipp->target_shields_delta, 0.0f);
	EXPECT_FLOAT_EQ(_shipp->weapon_energy, 30.0f);
	EXPECT_FLOAT_EQ(_shipp->target_weapon_energy_delta, 20.0f);
}
