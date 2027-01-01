#include <gtest/gtest.h>

#include "util/FSTestFixture.h"

#include "hud/hud.h"
#include "hud/hudparse.h"
#include "particle/ParticleManager.h"
#include "ship/ship.h"

#include <algorithm>

extern bool Ships_inited;

class HudParseTest : public test::FSTestFixture {
  public:
	HudParseTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS | INIT_FONTS)
	{
		pushModDir("hud");
	}

  protected:
	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		// ship classes create their default particle effects on construction
		particle::ParticleManager::init();

		Ship_info.clear();
		for (auto name : {"First Fighter", "Second Fighter", "Bare Fighter"}) {
			ship_info sip;
			strcpy_s(sip.name, name);
			Ship_info.push_back(std::move(sip));
		}
		Ships_inited = true;
	}
	void TearDown() override
	{
		hud_close();
		Ships_inited = false;
		Ship_info.clear();

		particle::ParticleManager::shutdown();
		test::FSTestFixture::TearDown();
	}

	static SCP_vector<int> gauge_types(const SCP_vector<SCP_polymorphic<HudGauge>>& gauges)
	{
		SCP_vector<int> types;
		for (const auto& gauge : gauges) {
			types.push_back(gauge->getObjectType());
		}
		std::sort(types.begin(), types.end());
		return types;
	}
};

TEST_F(HudParseTest, ship_retail_gauges)
{
	hud_positions_init();

	// the table defines no default gauges, so these are the whole retail HUD
	auto retail = gauge_types(default_hud_gauges);
	ASSERT_GT(retail.size(), 40u);

	// each ship keeps its own gauges and gets the rest of the retail ones, without duplicates
	EXPECT_EQ(gauge_types(Ship_info[0].hud_gauges), retail);
	EXPECT_EQ(gauge_types(Ship_info[1].hud_gauges), retail);

	// unless it doesn't ask for them
	EXPECT_EQ(gauge_types(Ship_info[2].hud_gauges), SCP_vector<int>{HUD_OBJECT_MESSAGES});
}
