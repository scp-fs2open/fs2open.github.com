#include <gtest/gtest.h>

#include <parse/parselo.h>
#include <parse/sexp.h>

#include <graphics/lens_flare.h>
#include <mission/missionparse.h>
#include <util/FSTestFixture.h>

#include <algorithm>

namespace {

struct lens_operator_expectation {
	const char* name;
	int op_const;
	int first_arg_type; // OPF for argnum 0
};

const lens_operator_expectation Lens_operators[] = {
	{"set-camera-lens", OP_SET_CAMERA_LENS, OPF_LENS_SYSTEM},
	{"set-lens-aperture", OP_SET_LENS_APERTURE, OPF_POSITIVE},
	{"set-lens-grating", OP_SET_LENS_GRATING, OPF_POSITIVE},
	{"set-lens-scratches", OP_SET_LENS_SCRATCHES, OPF_POSITIVE},
	{"set-lens-dust", OP_SET_LENS_DUST, OPF_POSITIVE},
	{"set-lens-flare-strength", OP_SET_LENS_FLARE_STRENGTH, OPF_POSITIVE},
};

} // namespace

TEST(SexpLens, OperatorsAreCategorisedAndDocumented)
{
	for (const auto& expected : Lens_operators) {
		SCOPED_TRACE(expected.name);

		// an uncategorised operator doesn't appear in FRED's menus at all
		EXPECT_EQ(get_category(expected.op_const), OP_CATEGORY_CHANGE);
		EXPECT_EQ(get_subcategory(expected.op_const), CHANGE_SUBCATEGORY_BACKGROUND_AND_NEBULA);

		EXPECT_EQ(query_operator_return_type(expected.op_const), OPR_NULL);

		// this function wants the index in the Operators table, not the OP_ constant
		const int op_index = find_operator_index(expected.op_const);
		ASSERT_GE(op_index, 0);
		EXPECT_EQ(query_operator_argument_type(op_index, 0), expected.first_arg_type);

		auto help = std::find_if(Sexp_help.begin(), Sexp_help.end(), [&expected](const sexp_help_struct& h) {
			return h.id == expected.op_const;
		});
		EXPECT_NE(help, Sexp_help.end()) << "operator has no help text";
	}

	// A negative curvature bows the blades inward
	EXPECT_EQ(query_operator_argument_type(find_operator_index(OP_SET_LENS_APERTURE), 2), OPF_NUMBER);
}

class SexpLensTableTest : public test::FSTestFixture {
  public:
	SexpLensTableTest() : test::FSTestFixture(INIT_CFILE) {}

	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		graphics::lens_flare_init();
	}

	void TearDown() override
	{
		graphics::lens_flare_close();
		test::FSTestFixture::TearDown();
	}
};

// An unknown lens name must not stop the load of a mission. The operator gives a warning when it runs.
TEST_F(SexpLensTableTest, UnknownLensNamePassesTheSyntaxCheck)
{
	init_sexp();

	for (const char* text : {"( set-camera-lens \"tessar_50mm\" )", "( set-camera-lens \"no_such_lens\" )"}) {
		SCOPED_TRACE(text);
		SCP_string buf = text;
		char* old_mp = Mp;
		Mp = buf.data();
		const int node = get_sexp_main();
		Mp = old_mp;
		ASSERT_GE(node, 0);

		int bad_node = -1;
		EXPECT_EQ(check_sexp_syntax(node, OPR_NULL, 1, &bad_node), 0);
		free_sexp2(node);
	}
}

// Each argument has a different value, so an argument that goes to the wrong field fails the test.
TEST_F(SexpLensTableTest, IrisOperatorsWriteEveryArgumentToItsField)
{
	init_sexp();

	const int idx = graphics::lens_flare_lookup("angenieux_100mm");
	ASSERT_GE(idx, 0);
	graphics::lens_flare_switch_to("angenieux_100mm");

	run_sexp("( set-lens-aperture 7 21 -31 4 )");
	run_sexp("( set-lens-grating 51 52 53 54 55 )");
	run_sexp("( set-lens-scratches 61 62 63 64 165 66 17 )");
	run_sexp("( set-lens-dust 71 72 73 14 )");

	graphics::lens_aperture expected;
	expected.blades = 7;
	expected.rotation = 21.0f;
	expected.curvature = -0.31f;
	expected.softness = 0.04f;
	expected.grating.strength = 0.51f;
	expected.grating.density = 0.52f;
	expected.grating.length = 0.53f;
	expected.grating.width = 0.54f;
	expected.grating.softness = 0.55f;
	expected.scratches.strength = 0.61f;
	expected.scratches.density = 0.62f;
	expected.scratches.length = 0.63f;
	expected.scratches.width = 0.64f;
	expected.scratches.rotation = 165.0f;
	expected.scratches.rotation_variation = 0.66f;
	expected.scratches.softness = 0.17f;
	expected.dust.strength = 0.71f;
	expected.dust.density = 0.72f;
	expected.dust.radius = 0.73f;
	expected.dust.softness = 0.14f;

	graphics::lens_aperture actual = graphics::lens_flare_effective_settings(idx).aperture;
	EXPECT_EQ(actual.blades, expected.blades);
	for (const auto& field : Lens_aperture_mission_fields) {
		SCOPED_TRACE(field.token);
		EXPECT_FLOAT_EQ(field.ref(actual), field.ref(expected));
	}

	// An argument that is not given keeps its value
	run_sexp("( set-lens-aperture 5 )");
	actual = graphics::lens_flare_effective_settings(idx).aperture;
	EXPECT_EQ(actual.blades, 5);
	EXPECT_FLOAT_EQ(actual.rotation, expected.rotation);
	EXPECT_FLOAT_EQ(actual.dust.softness, expected.dust.softness);

	graphics::lens_flare_reset_for_level();
}

// This test runs the operator itself,
// so that it also checks the argument order and the baseline that the operator uses.
TEST_F(SexpLensTableTest, FlareStrengthOperatorScalesAgainstTheBaseline)
{
	init_sexp();

	const int idx = graphics::lens_flare_lookup("angenieux_100mm");
	ASSERT_GE(idx, 0);
	graphics::lens_flare_switch_to("angenieux_100mm");
	const graphics::lens_settings tabled = graphics::lens_flare_resolve_settings(idx, {});

	auto expect_scaled = [&tabled, idx](float factor, int max_ghosts) {
		const graphics::lens_settings now = graphics::lens_flare_effective_settings(idx);
		EXPECT_FLOAT_EQ(now.intensity, tabled.intensity * factor);
		EXPECT_FLOAT_EQ(now.ghost_brightness, tabled.ghost_brightness * factor);
		EXPECT_FLOAT_EQ(now.starburst_brightness, tabled.starburst_brightness * factor);
		EXPECT_FLOAT_EQ(now.starburst_scale, tabled.starburst_scale * factor);
		EXPECT_EQ(now.max_ghosts, max_ghosts);
		EXPECT_EQ(now.aperture, tabled.aperture);
	};

	run_sexp("( set-lens-flare-strength 50 50 50 50 5 )");
	expect_scaled(0.5f, 5);

	// A repeated call gives the same values. It does not halve them again.
	run_sexp("( set-lens-flare-strength 50 50 50 50 5 )");
	expect_scaled(0.5f, 5);

	// 0 and then 100 restore the baseline. An argument that is not given keeps its value.
	run_sexp("( set-lens-flare-strength 0 0 0 0 )");
	expect_scaled(0.0f, 5);
	run_sexp("( set-lens-flare-strength 100 100 100 100 )");
	expect_scaled(1.0f, 5);

	graphics::lens_flare_reset_for_level();
}

// set-lens-flare-strength stores factors, not values. Thus a strength that a
// mission sets before set-camera-lens applies to the new lens as a percentage of
// that lens, and the tabled $Intensity: of the old lens does not carry over.
TEST_F(SexpLensTableTest, FlareStrengthOperatorKeepsItsFactorsAcrossALensChange)
{
	init_sexp();

	const int heliar = graphics::lens_flare_lookup("color_heliar_105mm");
	const int tessar = graphics::lens_flare_lookup("tessar_50mm");
	ASSERT_GE(heliar, 0);
	ASSERT_GE(tessar, 0);
	// The test needs two lenses with a different tabled $Intensity:
	ASSERT_NE(graphics::lens_flare_get_system(heliar)->intensity, graphics::lens_flare_get_system(tessar)->intensity);

	graphics::lens_flare_switch_to("color_heliar_105mm");
	run_sexp("( set-lens-flare-strength 50 50 50 50 )");
	run_sexp("( set-camera-lens \"tessar_50mm\" )");
	ASSERT_EQ(graphics::lens_flare_active_lens(), tessar);

	const graphics::lens_settings tabled = graphics::lens_flare_resolve_settings(tessar, {});
	const graphics::lens_settings now = graphics::lens_flare_effective_settings(tessar);
	EXPECT_FLOAT_EQ(now.intensity, tabled.intensity * 0.5f);
	EXPECT_FLOAT_EQ(now.ghost_brightness, tabled.ghost_brightness * 0.5f);
	EXPECT_FLOAT_EQ(now.starburst_brightness, tabled.starburst_brightness * 0.5f);
	EXPECT_FLOAT_EQ(now.starburst_scale, tabled.starburst_scale * 0.5f);
	// The call had no fifth argument, so the ghost count of heliar does not carry over.
	ASSERT_NE(graphics::lens_flare_get_system(heliar)->max_ghosts, graphics::lens_flare_get_system(tessar)->max_ghosts);
	EXPECT_EQ(now.max_ghosts, tabled.max_ghosts);

	// The next mission starts with no factors.
	graphics::lens_flare_reset_for_level();
	graphics::lens_flare_switch_to("tessar_50mm");
	EXPECT_FLOAT_EQ(graphics::lens_flare_effective_settings(tessar).intensity, tabled.intensity);
}

// The mission can set the strength before it mounts a lens. The harness makes an exception of each
// warning, so this also makes sure that there is none.
TEST_F(SexpLensTableTest, FlareStrengthOperatorNeedsNoLens)
{
	init_sexp();

	const int tessar = graphics::lens_flare_lookup("tessar_50mm");
	ASSERT_GE(tessar, 0);
	graphics::lens_flare_switch_to(LENS_NAME_NONE);
	ASSERT_EQ(graphics::lens_flare_active_lens(), -1);

	run_sexp("( set-lens-flare-strength 50 100 100 100 7 )");
	run_sexp("( set-camera-lens \"tessar_50mm\" )");

	const graphics::lens_settings now = graphics::lens_flare_effective_settings(tessar);
	EXPECT_FLOAT_EQ(now.intensity, graphics::lens_flare_get_system(tessar)->intensity * 0.5f);
	EXPECT_EQ(now.max_ghosts, 7);

	graphics::lens_flare_reset_for_level();
}

// A fifth argument that is not a number does not write the ghost count. Otherwise the
// ghost count of the current lens goes into the overrides and stays after a lens change.
TEST_F(SexpLensTableTest, FlareStrengthOperatorIgnoresANaNGhostCount)
{
	init_sexp();

	const int heliar = graphics::lens_flare_lookup("color_heliar_105mm");
	const int tessar = graphics::lens_flare_lookup("tessar_50mm");
	ASSERT_GE(heliar, 0);
	ASSERT_GE(tessar, 0);
	ASSERT_NE(graphics::lens_flare_get_system(heliar)->max_ghosts, graphics::lens_flare_get_system(tessar)->max_ghosts);

	graphics::lens_flare_switch_to("color_heliar_105mm");
	// The mission has no ships, so hits-left gives NaN.
	run_sexp("( set-lens-flare-strength 100 100 100 100 ( hits-left \"No Such Ship\" ) )");
	run_sexp("( set-camera-lens \"tessar_50mm\" )");
	ASSERT_EQ(graphics::lens_flare_active_lens(), tessar);

	const graphics::lens_settings tabled = graphics::lens_flare_resolve_settings(tessar, {});
	EXPECT_EQ(graphics::lens_flare_effective_settings(tessar).max_ghosts, tabled.max_ghosts);

	graphics::lens_flare_reset_for_level();
}
