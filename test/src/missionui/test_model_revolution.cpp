#include <gtest/gtest.h>

#include "missionui/missionscreencommon.h"
#include "particle/ParticleManager.h"
#include "ship/ship.h"
#include "util/FSTestFixture.h"

class ModelRevolutionTest : public test::FSTestFixture {
  public:
	ModelRevolutionTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS) {}

  protected:
	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		// ship classes create their default particle effects on construction
		particle::ParticleManager::init();
		Ship_types.assign(1, ship_type_info());
	}
	void TearDown() override
	{
		Ship_types.clear();
		particle::ParticleManager::shutdown();
		test::FSTestFixture::TearDown();
	}
};

TEST_F(ModelRevolutionTest, unset_follows_the_size_and_zero_does_not_turn)
{
	ship_info sip;
	EXPECT_FLOAT_EQ(get_model_revolution_time(&sip), REVOLUTION_RATE); // no ship type at all

	sip.class_type = 0;
	sip.flags.set(Ship::Info_Flags::Capital);
	EXPECT_FLOAT_EQ(get_model_revolution_time(&sip), REVOLUTION_RATE * 3.0f);

	Ship_types[0].menu_model_revolution_time = 20.0f;
	EXPECT_FLOAT_EQ(get_model_revolution_time(&sip), 20.0f);

	Ship_types[0].menu_model_revolution_time = 0.0f;
	EXPECT_FLOAT_EQ(get_model_revolution_time(&sip), 0.0f);

	// the angle a model stands at must not depend on the model shown before it
	float angle = 1.0f;
	advance_model_rotation(&angle, 0.1f, get_model_revolution_time(&sip));
	const float standing = angle;
	angle = 5.0f;
	advance_model_rotation(&angle, 0.1f, get_model_revolution_time(&sip));
	EXPECT_FLOAT_EQ(angle, standing);
}
