#include <gtest/gtest.h>

#include <util/FSTestFixture.h>
#include <util/test_util.h>

#include <osapi/dialogs.h>

#include <graphics/lens_flare.h>
#include <graphics/lens_flare_internal.h>
#include <parse/parselo.h>
#include <render/3d.h>
#include <species_defs/species_defs.h>
#include <starfield/starfield.h>

#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <utility>

using namespace graphics;

// These have no other user outside starfield.cpp
extern void parse_startbl(const char* filename);
extern bool stars_sun_bitmap_has_camera_lens_flare(int bitmap_idx);

namespace {

// Thick biconvex singlet (R1=100, R2=-100, n=1.5, d=2) with the stop embedded
// mid-glass so no extra air gaps skew the analytic reference values.
lens_system make_singlet()
{
	lens_system ls;
	ls.name = "test_singlet";
	ls.coating_wavelength = 0.0f; // uncoated

	lens_surface front;
	front.radius = 100.0f;
	front.thickness = 1.0f;
	front.n = 1.5f;
	ls.surfaces.push_back(front);

	lens_surface stop;
	stop.thickness = 1.0f;
	stop.is_stop = true;
	ls.surfaces.push_back(stop);

	lens_surface back;
	back.radius = -100.0f;
	back.thickness = 10.0f; // ignored; sensor distance is computed
	back.n = 1.0f;
	ls.surfaces.push_back(back);

	return ls;
}

} // namespace

TEST(LensFlare, FresnelIdealQuarterWaveCoating)
{
	// With nc = sqrt(n1*n2) exactly (here 1.38 = sqrt(1.9044)) a quarter-wave
	// coating cancels reflection completely at its design wavelength
	float r = lens_flare_fresnel_reflectance(1.0f, 1.9044f, 550.0f, 550.0f);
	EXPECT_NEAR(r, 0.0f, 1e-6f);

	// Away from the design wavelength some reflection returns, but still far
	// below the uncoated value
	float uncoated = lens_flare_fresnel_reflectance(1.0f, 1.9044f, 0.0f, 400.0f);
	float coated = lens_flare_fresnel_reflectance(1.0f, 1.9044f, 550.0f, 400.0f);
	EXPECT_GT(coated, 0.0f);
	EXPECT_LT(coated, uncoated);
}

TEST(LensFlare, FftDeltaAndRoundtrip)
{
	const int size = 16;

	// FFT of a delta at the origin is a constant
	SCP_vector<std::complex<float>> data(size * size, {0.0f, 0.0f});
	data[0] = {1.0f, 0.0f};
	lens_flare_fft2d(data, size, false);
	for (const auto& v : data) {
		EXPECT_NEAR(v.real(), 1.0f, 1e-4f);
		EXPECT_NEAR(v.imag(), 0.0f, 1e-4f);
	}

	// Forward + inverse returns the input
	SCP_vector<std::complex<float>> orig(size * size);
	for (int i = 0; i < size * size; i++) {
		orig[i] = {sinf(i * 0.37f), cosf(i * 0.11f)};
	}
	SCP_vector<std::complex<float>> work = orig;
	lens_flare_fft2d(work, size, false);
	lens_flare_fft2d(work, size, true);
	for (int i = 0; i < size * size; i++) {
		EXPECT_NEAR(work[i].real(), orig[i].real(), 1e-3f);
		EXPECT_NEAR(work[i].imag(), orig[i].imag(), 1e-3f);
	}
}

TEST(LensFlare, SingletFocalLengthAndGhostCount)
{
	lens_system ls = make_singlet();
	ASSERT_TRUE(lens_flare_precompute(ls));

	// Thick-lens references: 1/f = (n-1)*(1/R1 - 1/R2 + (n-1)*d/(n*R1*R2)),
	// BFD = f*(1 - (n-1)*d/(n*R1))
	EXPECT_NEAR(ls.efl, 100.3344f, 0.01f);
	EXPECT_NEAR(ls.bfd, 99.6656f, 0.01f);

	// Two refractive surfaces (the stop doesn't reflect) -> exactly one
	// two-reflection ghost
	ASSERT_EQ(ls.ghosts.size(), 1u);
	EXPECT_EQ(ls.ghosts[0].surf_first, 2);
	EXPECT_EQ(ls.ghosts[0].surf_second, 0);

	// Uncoated air/glass reflections: R = 0.04 each, product 1.6e-3
	EXPECT_NEAR(ls.ghosts[0].reflectance[1], 0.04f * 0.04f, 1e-5f);
}

TEST(LensFlare, GhostMatricesAreUnimodular)
{
	// Ghost paths start and end in air, so det(Ms * Ma) == 1 must hold for
	// every ghost and wavelength (ray-transfer matrix invariant)
	lens_system ls = make_singlet();

	// Add a cemented doublet behind the stop for more surfaces/ghost paths;
	// the exit of the doublet flows into the original back surface (1.58 -> 1.0)
	// so all four glass interfaces stay refractive
	lens_surface extra1;
	extra1.radius = 50.0f;
	extra1.thickness = 3.0f;
	extra1.n = 1.62f;
	extra1.abbe = 36.0f;
	lens_surface extra2;
	extra2.radius = -75.0f;
	extra2.thickness = 10.0f;
	extra2.n = 1.58f;
	ls.surfaces.insert(ls.surfaces.end() - 1, extra1);
	ls.surfaces.insert(ls.surfaces.end() - 1, extra2);

	ASSERT_TRUE(lens_flare_precompute(ls));

	// Four refractive surfaces give at most C(4,2) = 6 ghost paths. The precompute can drop faint ones.
	ASSERT_FALSE(ls.ghosts.empty());
	EXPECT_LE(ls.ghosts.size(), 6u);

	for (const auto& ghost : ls.ghosts) {
		for (int wl = 0; wl < 3; wl++) {
			const float* ma = ghost.ma[wl];
			const float* ms = ghost.ms[wl];
			float a = ms[0] * ma[0] + ms[1] * ma[2];
			float b = ms[0] * ma[1] + ms[1] * ma[3];
			float c = ms[2] * ma[0] + ms[3] * ma[2];
			float d = ms[2] * ma[1] + ms[3] * ma[3];
			EXPECT_NEAR(a * d - b * c, 1.0f, 1e-3f);
		}
	}
}

TEST(LensFlare, PrecomputeRejectsAnInvalidPrescription)
{
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const std::pair<const char*, std::function<void(lens_system&)>> defects[] = {
		{"no surfaces", [](lens_system& ls) { ls.surfaces.clear(); }},
		{"index of 0", [](lens_system& ls) { ls.surfaces[0].n = 0.0f; }},
		{"nan index", [nan](lens_system& ls) { ls.surfaces[0].n = nan; }},
		{"nan radius", [nan](lens_system& ls) { ls.surfaces[0].radius = nan; }},
		{"nan thickness", [nan](lens_system& ls) { ls.surfaces[0].thickness = nan; }},
		{"nan sensor width", [nan](lens_system& ls) { ls.sensor_width = nan; }},
		{"aperture radius of 0", [](lens_system& ls) { ls.aperture_radius = 0.0f; }},
		{"negative index for red or blue", [](lens_system& ls) { ls.surfaces[0].abbe = 0.05f; }},
	};
	for (const auto& defect : defects) {
		SCOPED_TRACE(defect.first);
		lens_system ls = make_singlet();
		defect.second(ls);
		SCP_string reason;
		EXPECT_FALSE(lens_flare_precompute(ls, &reason));
		EXPECT_FALSE(reason.empty());
	}
}

class LensFlareTableTest : public test::FSTestFixture {
  public:
	LensFlareTableTest() : test::FSTestFixture(INIT_CFILE) {}

	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		lens_flare_init();
	}

	void TearDown() override
	{
		lens_flare_close();
		test::FSTestFixture::TearDown();
	}
};

// The parser drops a lens with an unusable prescription, so look for each shipped lens by name.
TEST_F(LensFlareTableTest, ShippedLensesParseAndPrecompute)
{
	static const char* const shipped[] = {"angenieux_100mm", "tessar_50mm", "canon_70_200mm", "kodak_100mm",
		"leica_35mm", "nikon_50_135mm", "color_heliar_105mm", "zeiss_master_prime_50mm"};
	for (const char* name : shipped) {
		EXPECT_GE(lens_flare_lookup(name), 0) << "lens '" << name << "' is missing from lens_flares.tbl";
	}

	const int count = lens_flare_num_systems();
	ASSERT_GE(count, sz2i(std::size(shipped)));

	for (int i = 0; i < count; i++) {
		const lens_system* ls = lens_flare_get_system(i);
		ASSERT_NE(ls, nullptr);
		SCOPED_TRACE(ls->name);

		EXPECT_LE(sz2i(ls->ghosts.size()), MAX_LENS_FLARE_GHOSTS);
		EXPECT_GT(ls->max_ghosts, 0);
		EXPECT_GT(ls->anamorphic.squeeze, 0.0f);
		EXPECT_GE(ls->anamorphic.streak.strength, 0.0f);

		for (const auto& ghost : ls->ghosts) {
			for (int wl = 0; wl < 3; wl++) {
				const float* ma = ghost.ma[wl];
				const float* ms = ghost.ms[wl];
				for (int k = 0; k < 4; k++) {
					ASSERT_TRUE(std::isfinite(ma[k]));
					ASSERT_TRUE(std::isfinite(ms[k]));
				}
				// ghost paths start and end in air (see GhostMatricesAreUnimodular)
				float a = ms[0] * ma[0] + ms[1] * ma[2];
				float b = ms[0] * ma[1] + ms[1] * ma[3];
				float c = ms[2] * ma[0] + ms[3] * ma[2];
				float d = ms[2] * ma[1] + ms[3] * ma[3];
				EXPECT_NEAR(a * d - b * c, 1.0f, 1e-2f);
				EXPECT_GT(ghost.reflectance[wl], 0.0f);
				EXPECT_LT(ghost.reflectance[wl], 1.0f);
			}
		}
	}
}

// The corners of the polygon are on the iris radius and the blade midpoints on the apothem. The
// curvature moves the midpoints out to a circle.
TEST(LensFlareAperture, ShapeGeometry)
{
	lens_flare_textures tex;

	// probe the mask along a ray and report where transmission crosses 0.5
	auto boundary = [&tex](float angle_deg) {
		const int size = tex.aperture_size;
		float dx = cosf(fl_radians(angle_deg));
		float dy = sinf(fl_radians(angle_deg));
		float prev = 1.0f;
		for (int i = 1; i < 2000; i++) {
			float r = i / 2000.0f * 1.4f;
			int x = static_cast<int>((r * dx + 1.0f) * 0.5f * size);
			int y = static_cast<int>((r * dy + 1.0f) * 0.5f * size);
			if (x < 0 || x >= size || y < 0 || y >= size) {
				return r;
			}
			float v = tex.aperture[static_cast<size_t>(y) * size + x] / 255.0f;
			if (prev >= 0.5f && v < 0.5f) {
				return r;
			}
			prev = v;
		}
		return -1.0f;
	};

	const float iris = 0.9f;
	const float apothem = iris * cosf(PI / 6.0f);

	lens_aperture ap;
	ap.blades = 6;
	ap.rotation = 0.0f;
	ap.curvature = 0.0f;

	// straight blades: corners on the +x axis (and every 60 deg from it),
	// midpoints pulled in to the apothem
	lens_flare_generate_aperture_mask(ap, &tex);
	EXPECT_NEAR(boundary(0.0f), iris, 0.01f);
	EXPECT_NEAR(boundary(60.0f), iris, 0.01f);
	EXPECT_NEAR(boundary(30.0f), apothem, 0.01f);

	// full curvature lifts the midpoints to the corner radius (a circle)
	ap.curvature = 1.0f;
	lens_flare_generate_aperture_mask(ap, &tex);
	EXPECT_NEAR(boundary(30.0f), iris, 0.01f);

	// negative curvature bows them inward instead, past the straight-blade case
	ap.curvature = -1.0f;
	lens_flare_generate_aperture_mask(ap, &tex);
	EXPECT_LT(boundary(30.0f), apothem - 0.05f);

	// rotation carries the corners with it
	ap.curvature = 0.0f;
	ap.rotation = 30.0f;
	lens_flare_generate_aperture_mask(ap, &tex);
	EXPECT_NEAR(boundary(30.0f), iris, 0.01f);
}

// Each layer must darken the mask.
TEST(LensFlareAperture, ImperfectionLayers)
{
	lens_flare_textures tex;
	auto transmission = [&tex](const lens_aperture& ap) {
		lens_flare_generate_aperture_mask(ap, &tex);
		double sum = 0.0;
		for (auto v : tex.aperture) {
			sum += v;
		}
		return sum / static_cast<double>(tex.aperture.size()) / 255.0;
	};

	const double base = transmission(lens_aperture());
	EXPECT_GT(base, 0.1);
	EXPECT_LT(base, 1.0);

	lens_aperture grating;
	grating.grating.strength = 1.0f;
	EXPECT_LT(transmission(grating), base);

	// Scratches and dust have a random position on the full mask, which has an area of 4. With small
	// and few stamps, the dark part of the iris is thus about count * stamp area / 4. A scatter that
	// puts stamps outside the mask gives much less.
	lens_aperture scratches;
	scratches.scratches.strength = 1.0f;
	scratches.scratches.density = 0.2f;
	scratches.scratches.length = 0.1f;
	scratches.scratches.width = 0.1f;
	const double scratch_cover = 200 * (0.1 * 0.01) / 4.0;
	EXPECT_NEAR(1.0 - transmission(scratches) / base, scratch_cover, scratch_cover * 0.4);

	lens_aperture dust;
	dust.dust.strength = 1.0f;
	dust.dust.density = 0.2f;
	dust.dust.radius = 0.2f;
	const double dust_cover = 200 * (PI * 0.02 * 0.02) / 4.0;
	EXPECT_NEAR(1.0 - transmission(dust) / base, dust_cover, dust_cover * 0.4);
}

TEST(LensFlareAperture, CheckFindsValuesOutOfRange)
{
	lens_aperture ap;
	EXPECT_TRUE(lens_flare_check_aperture(ap).empty());

	ap.blades = MAX_LENS_APERTURE_BLADES + 1;
	ap.scratches.softness = 1.0f;
	ap.dust.softness = std::numeric_limits<float>::quiet_NaN();
	EXPECT_EQ(lens_flare_check_aperture(ap).size(), 3u);
}

// The backends cache their copy of the textures. An edit of the iris must change the generation and
// the starburst. An override with the same iris, or a level change, must not.
TEST_F(LensFlareTableTest, OnlyADifferentIrisRebuildsTheTextures)
{
	const int idx = lens_flare_lookup("angenieux_100mm");
	ASSERT_GE(idx, 0);

	const auto* tabled = lens_flare_get_textures(idx);
	ASSERT_NE(tabled, nullptr);
	const SCP_vector<float> tabled_starburst = tabled->starburst;
	const unsigned int generation = lens_flare_get_texture_generation();

	lens_aperture iris = lens_flare_get_system(idx)->aperture;
	lens_flare_overrides().aperture = iris;
	lens_flare_overrides_changed();
	ASSERT_FALSE(lens_flare_aperture_edit_pending());
	ASSERT_NE(lens_flare_get_textures(idx), nullptr);
	EXPECT_EQ(lens_flare_get_texture_generation(), generation);

	// The reset also permits an immediate rebuild for the next edit
	lens_flare_reset_for_level();
	ASSERT_NE(lens_flare_get_textures(idx), nullptr);
	EXPECT_EQ(lens_flare_get_texture_generation(), generation);

	iris.blades = 3;
	iris.rotation = 40.0f;
	lens_flare_overrides().aperture = iris;
	lens_flare_overrides_changed();
	ASSERT_FALSE(lens_flare_aperture_edit_pending());
	const auto* edited = lens_flare_get_textures(idx);
	ASSERT_NE(edited, nullptr);
	EXPECT_NE(lens_flare_get_texture_generation(), generation);
	EXPECT_NE(edited->starburst, tabled_starburst);
	EXPECT_NE(lens_flare_get_system(idx)->aperture.blades, 3) << "the override changed the lens";
}

// An override of the iris applies to all lenses, so a lens change keeps the textures
TEST_F(LensFlareTableTest, LensChangeWithTheSameIrisKeepsTheTextures)
{
	const int first = lens_flare_lookup("angenieux_100mm");
	const int second = lens_flare_lookup("tessar_50mm");
	ASSERT_GE(first, 0);
	ASSERT_GE(second, 0);

	lens_aperture iris;
	iris.blades = 5;
	lens_flare_overrides().aperture = iris;
	lens_flare_overrides_changed();

	const lens_flare_textures* textures = lens_flare_get_textures(first);
	ASSERT_NE(textures, nullptr);
	const unsigned int generation = lens_flare_get_texture_generation();
	EXPECT_EQ(lens_flare_get_textures(second), textures);
	EXPECT_EQ(lens_flare_get_texture_generation(), generation);

	// Without the override, the two lenses have a different iris
	lens_flare_reset_for_level();
	ASSERT_NE(lens_flare_get_textures(first), nullptr);
	const unsigned int tabled = lens_flare_get_texture_generation();
	ASSERT_NE(lens_flare_get_textures(second), nullptr);
	EXPECT_NE(lens_flare_get_texture_generation(), tabled);
}

// The table of this test declares a $Default Lens:, and the shipped table does not.
class LensFlareDefaultLensTest : public test::FSTestFixture {
  public:
	LensFlareDefaultLensTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("graphics");
		pushModDir("lens_flare");
		pushModDir("default_lens");
	}

	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		lens_flare_init();
	}

	void TearDown() override
	{
		lens_flare_close();
		test::FSTestFixture::TearDown();
	}
};

TEST_F(LensFlareDefaultLensTest, TheDefaultLensIsMounted)
{
	const int declared = lens_flare_lookup("default_test_lens");
	ASSERT_GE(declared, 0) << "the modular *-lens.tbm was not picked up at all";
	EXPECT_STREQ(lens_flare_default_name(), "default_test_lens");
	EXPECT_EQ(lens_flare_active_lens(), declared);
}

// This fixture only parses the table, because the bitmaps of the suns do not exist.
class SunCameraLensFlareTest : public test::FSTestFixture {
  public:
	SunCameraLensFlareTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("graphics");
		pushModDir("lens_flare");
		pushModDir("sun_flare_opt_in");
	}

	void TearDown() override
	{
		// Remove the suns of this table, or a later test finds them
		stars_close();
		test::FSTestFixture::TearDown();
	}

	static bool sun_flares(const char* name)
	{
		const int idx = stars_find_sun(name);
		EXPECT_GE(idx, 0) << "sun '" << name << "' did not parse out of the test stars.tbl";
		return stars_sun_bitmap_has_camera_lens_flare(idx);
	}
};

TEST_F(SunCameraLensFlareTest, CameraLensFlareOptInOverridesTheFlareFallback)
{
	parse_startbl("stars.tbl");

	// A lens must not add flares to existing content
	EXPECT_FALSE(sun_flares("SunNeither"));

	// Without the option, the sprite $Flare: block selects the sun
	EXPECT_TRUE(sun_flares("SunLegacyFlareOnly"));

	// The option alone is sufficient
	EXPECT_TRUE(sun_flares("SunLensOnly"));

	// The option has priority over the $Flare: block
	EXPECT_FALSE(sun_flares("SunFlareButNoLens"));

	// $NoGlare: follows the option in the table
	EXPECT_TRUE(sun_flares("SunLensAndNoGlare"));
}

class LensFlareApertureTbmTest : public test::FSTestFixture {
  public:
	LensFlareApertureTbmTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("graphics");
		pushModDir("lens_flare");
		pushModDir("aperture_fields");
	}

	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		lens_flare_init();
	}

	void TearDown() override
	{
		lens_flare_close();
		test::FSTestFixture::TearDown();
	}
};

TEST_F(LensFlareApertureTbmTest, ParsesEveryApertureField)
{
	const int idx = lens_flare_lookup("aperture_test_lens");
	ASSERT_GE(idx, 0) << "the modular *-lens.tbm was not picked up at all";

	const lens_system* ls = lens_flare_get_system(idx);
	ASSERT_NE(ls, nullptr);
	const lens_aperture& ap = ls->aperture;

	EXPECT_EQ(ap.blades, 11);
	EXPECT_FLOAT_EQ(ap.rotation, 21.0f);
	EXPECT_FLOAT_EQ(ap.curvature, 0.31f);
	EXPECT_FLOAT_EQ(ap.softness, 0.041f);

	EXPECT_FLOAT_EQ(ap.grating.strength, 0.51f);
	EXPECT_FLOAT_EQ(ap.grating.density, 0.52f);
	EXPECT_FLOAT_EQ(ap.grating.length, 0.53f);
	EXPECT_FLOAT_EQ(ap.grating.width, 0.54f);
	EXPECT_FLOAT_EQ(ap.grating.softness, 0.055f);

	EXPECT_FLOAT_EQ(ap.scratches.strength, 0.61f);
	EXPECT_FLOAT_EQ(ap.scratches.density, 0.62f);
	EXPECT_FLOAT_EQ(ap.scratches.length, 0.63f);
	EXPECT_FLOAT_EQ(ap.scratches.width, 0.64f);
	EXPECT_FLOAT_EQ(ap.scratches.rotation, 65.0f);
	EXPECT_FLOAT_EQ(ap.scratches.rotation_variation, 0.66f);
	EXPECT_FLOAT_EQ(ap.scratches.softness, 0.067f);

	EXPECT_FLOAT_EQ(ap.dust.strength, 0.71f);
	EXPECT_FLOAT_EQ(ap.dust.density, 0.72f);
	EXPECT_FLOAT_EQ(ap.dust.radius, 0.73f);
	EXPECT_FLOAT_EQ(ap.dust.softness, 0.074f);

	// The fields after the aperture block
	EXPECT_FALSE(ls->starburst);
	EXPECT_TRUE(ls->keep_sun_bitmap);
	EXPECT_FLOAT_EQ(ls->intensity, 0.25f);
	EXPECT_EQ(ls->max_ghosts, 7);
	EXPECT_FLOAT_EQ(ls->entrance_radius, 20.0f);
	EXPECT_FLOAT_EQ(ls->aperture_radius, 14.0f);
	EXPECT_FLOAT_EQ(ls->anamorphic.squeeze, 1.75f);
	EXPECT_FLOAT_EQ(ls->anamorphic.streak.strength, 0.81f);
	EXPECT_FLOAT_EQ(ls->anamorphic.streak.length, 0.82f);
	EXPECT_FLOAT_EQ(ls->anamorphic.streak.thickness, 0.083f);
	EXPECT_FLOAT_EQ(ls->anamorphic.streak.tint[0], 0.84f);
	EXPECT_FLOAT_EQ(ls->anamorphic.streak.tint[1], 0.85f);
	EXPECT_FLOAT_EQ(ls->anamorphic.streak.tint[2], 0.86f);

	// and the tbm must not have disturbed the built-in table
	EXPECT_GE(lens_flare_lookup("angenieux_100mm"), 0);
}

TEST_F(LensFlareTableTest, EveryOverrideReachesTheResolvedSettings)
{
	const int idx = lens_flare_lookup("tessar_50mm");
	ASSERT_GE(idx, 0);
	const lens_system* lens = lens_flare_get_system(idx);
	ASSERT_NE(lens, nullptr);
	const lens_settings tabled = lens_flare_resolve_settings(idx, lens_flare_overrides());

	lens_overrides& ov = lens_flare_overrides();
	EXPECT_FALSE(ov.any());
	lens_overrides only_keep;
	only_keep.keep_sun_bitmap = true;
	EXPECT_TRUE(only_keep.any());
	EXPECT_NE(only_keep, ov);

	lens_aperture ap = tabled.aperture;
	ap.blades = 3;
	ap.rotation = 25.0f;
	ap.dust.strength = 0.6f;
	ov.aperture = ap;

	lens_anamorphic an;
	an.squeeze = 2.5f;
	an.streak.strength = 0.8f;
	an.streak.length = 3.0f;
	ov.anamorphic = an;

	ov.intensity = tabled.intensity + 1.0f;
	ov.starburst = !tabled.starburst;
	ov.starburst_scale = tabled.starburst_scale + 1.5f;
	ov.keep_sun_bitmap = !tabled.keep_sun_bitmap;
	ov.max_ghosts = 5;
	ov.ghost_brightness = 123.0f;
	ov.starburst_brightness = 4.5f;
	lens_flare_overrides_changed();

	const lens_settings eff = lens_flare_resolve_settings(idx, lens_flare_overrides());
	EXPECT_EQ(eff.aperture, ap);
	EXPECT_EQ(eff.anamorphic, an);
	EXPECT_FLOAT_EQ(eff.intensity, tabled.intensity + 1.0f);
	EXPECT_EQ(eff.starburst, !tabled.starburst);
	EXPECT_FLOAT_EQ(eff.starburst_scale, tabled.starburst_scale + 1.5f);
	EXPECT_EQ(eff.keep_sun_bitmap, !tabled.keep_sun_bitmap);
	EXPECT_EQ(eff.max_ghosts, 5);
	EXPECT_FLOAT_EQ(eff.ghost_brightness, 123.0f);
	EXPECT_FLOAT_EQ(eff.starburst_brightness, 4.5f);

	// None of it reached the lens, so all of it goes away at once
	EXPECT_EQ(lens->aperture, tabled.aperture);
	EXPECT_EQ(lens->anamorphic, tabled.anamorphic);

	// After the reset, the next request must make new textures, or the backends keep those of the override
	ASSERT_NE(lens_flare_get_textures(idx), nullptr);
	const unsigned int generation = lens_flare_get_texture_generation();
	lens_flare_reset_for_level();
	EXPECT_FALSE(lens_flare_overrides().any());
	ASSERT_NE(lens_flare_get_textures(idx), nullptr);
	EXPECT_NE(lens_flare_get_texture_generation(), generation);

	const lens_settings after = lens_flare_resolve_settings(idx, lens_flare_overrides());
	EXPECT_EQ(after.aperture, tabled.aperture);
	EXPECT_EQ(after.anamorphic, tabled.anamorphic);
	EXPECT_FLOAT_EQ(after.intensity, tabled.intensity);
	EXPECT_EQ(after.starburst, tabled.starburst);
	EXPECT_FLOAT_EQ(after.starburst_scale, tabled.starburst_scale);
	EXPECT_EQ(after.keep_sun_bitmap, tabled.keep_sun_bitmap);
	EXPECT_EQ(after.max_ghosts, tabled.max_ghosts);
	EXPECT_FLOAT_EQ(after.ghost_brightness, tabled.ghost_brightness);
	EXPECT_FLOAT_EQ(after.starburst_brightness, tabled.starburst_brightness);
}

TEST_F(LensFlareTableTest, ALabLensHasPriorityUntilTheNextLevel)
{
	const int angenieux = lens_flare_lookup("angenieux_100mm");
	ASSERT_GE(angenieux, 0);

	// The shipped table declares no default
	EXPECT_STREQ(lens_flare_default_name(), "");
	EXPECT_EQ(lens_flare_active_lens(), -1);

	lens_flare_set_lab_lens(angenieux);
	EXPECT_EQ(lens_flare_active_lens(), angenieux);
	lens_flare_clear_lab_lens();
	EXPECT_EQ(lens_flare_active_lens(), -1);

	lens_flare_set_lab_lens(angenieux);
	lens_flare_reset_for_level();
	EXPECT_EQ(lens_flare_active_lens(), -1);
}

// ---- thruster flares ----

namespace {

// The eye looks along +z at a nozzle in the origin. A nozzle with the normal (0, 0, -1) faces it squarely.
const vec3d Eye = {{{0.0f, 0.0f, -100.0f}}};

// The apparent size of one nozzle, or -1 when it gives no source
float nozzle_apparent(const vec3d& pnt, const vec3d& norm, float radius)
{
	float apparent = 0.0f;
	return lens_flare_nozzle_apparent(pnt, norm, radius, Eye, &apparent) ? apparent : -1.0f;
}

const vec3d Toward_eye = {{{0.0f, 0.0f, -1.0f}}};
const vec3d Away = {{{0.0f, 0.0f, 1.0f}}};

} // namespace

// Apparent size is the solid angle the nozzle subtends: it grows with the square
// of its radius and falls with the square of its distance. The distance term is
// what keeps a battle's worth of distant engines from each drawing at full
// strength, so it is worth pinning exactly.
TEST(LensFlareThrusters, ApparentSizeIsSolidAngle)
{
	// squarely facing, 100 units away, radius 1 -> pi * 1^2 / 100^2
	EXPECT_NEAR(nozzle_apparent(vmd_zero_vector, Toward_eye, 1.0f), PI / 10000.0f, 1e-9f);

	// twice the radius is four times the apparent size
	EXPECT_NEAR(nozzle_apparent(vmd_zero_vector, Toward_eye, 2.0f), 4.0f * PI / 10000.0f, 1e-9f);

	// half the distance is four times the apparent size
	const vec3d halfway = {{{0.0f, 0.0f, -50.0f}}};
	EXPECT_NEAR(nozzle_apparent(halfway, Toward_eye, 1.0f), PI / 2500.0f, 1e-9f);
}

// The flare fades in over the same first third of the hemisphere the thruster
// glow itself does (modelrender.cpp's `d *= 3`), so a flare can never appear on
// an engine whose glow is still invisible.
TEST(LensFlareThrusters, FacingFalloffMatchesTheGlow)
{
	// A nozzle that points away from the camera gives no source
	EXPECT_LT(nozzle_apparent(vmd_zero_vector, Away, 1.0f), 0.0f);

	const float square = nozzle_apparent(vmd_zero_vector, Toward_eye, 1.0f);

	// a normal tipped so that its cosine against the view is exactly 0.2
	const float cos_view = 0.2f;
	const vec3d tipped = {{{sqrtf(1.0f - (cos_view * cos_view)), 0.0f, -cos_view}}};
	EXPECT_NEAR(nozzle_apparent(vmd_zero_vector, tipped, 1.0f), 0.6f * square, 1e-6f);

	// and anything past a third of the hemisphere is simply full brightness
	const float past_third = 0.5f;
	const vec3d wide = {{{sqrtf(1.0f - (past_third * past_third)), 0.0f, -past_third}}};
	EXPECT_NEAR(nozzle_apparent(vmd_zero_vector, wide, 1.0f), square, 1e-6f);
}

// Glowpoints are allowed to carry a zero normal, and the thruster renderer reads
// that as "shines every way". The flare has to agree, or such a nozzle would
// silently never flare.
TEST(LensFlareThrusters, NullNormalShinesEveryWay)
{
	EXPECT_NEAR(nozzle_apparent(vmd_zero_vector, vmd_zero_vector, 1.0f), PI / 10000.0f, 1e-9f);
}

// The lab overrides every species at once and leaves the tabled values alone, so
// switching it off restores them without anything having to be backed up -- and
// leaving a mission drops it, the same way a lab lens is dropped.
TEST(LensFlareThrusters, LabOverrideBeatsTheSpeciesTableAndIsDroppedOnLevelReset)
{
	const auto saved_species = Species_info;
	Species_info.clear();

	species_info tabled;
	strcpy_s(tabled.species_name, "TestSpecies");
	tabled.thruster_flare.enabled = true;
	tabled.thruster_flare.intensity = 3.0f;
	Species_info.push_back(tabled);

	EXPECT_TRUE(lens_flare_thruster_settings(0).enabled);
	EXPECT_FLOAT_EQ(lens_flare_thruster_settings(0).intensity, 3.0f);
	EXPECT_FALSE(lens_flare_thruster_settings(-1).enabled) << "an unknown species must not flare";

	thruster_flare_info override_settings;
	override_settings.enabled = true;
	override_settings.intensity = 7.0f;
	lens_flare_lab_thruster_flare() = override_settings;

	EXPECT_FLOAT_EQ(lens_flare_thruster_settings(0).intensity, 7.0f);
	EXPECT_FLOAT_EQ(Species_info[0].thruster_flare.intensity, 3.0f) << "the override must not write to the table";
	// it applies to every species, including ones with no table entry of their own
	EXPECT_TRUE(lens_flare_thruster_settings(-1).enabled);

	lens_flare_reset_for_level();
	EXPECT_FLOAT_EQ(lens_flare_thruster_settings(0).intensity, 3.0f);

	Species_info = saved_species;
}

// The species-table half of the feature. Parsed here rather than through
// species_init(), which would drag in iff_defs for the shipped table's
// "$Default IFF:"; every entry a mod actually writes is a +nocreate that needs
// none of that.
extern void parse_species_tbl(const char* filename);

class ThrusterFlareTbmTest : public test::FSTestFixture {
  public:
	ThrusterFlareTbmTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("graphics");
		pushModDir("lens_flare");
		pushModDir("thruster_flare");
	}

	void SetUp() override
	{
		test::FSTestFixture::SetUp();

		// Stand in for whatever table the mod underneath us defined
		saved_species = Species_info;
		Species_info.clear();

		species_info existing;
		strcpy_s(existing.species_name, "ThrusterFlareTestSpecies");
		Species_info.push_back(existing);

		species_info bare;
		strcpy_s(bare.species_name, "ThrusterFlareDefaultsSpecies");
		Species_info.push_back(bare);

		parse_species_tbl("test-sdf.tbm");
	}

	void TearDown() override
	{
		Species_info = saved_species;
		test::FSTestFixture::TearDown();
	}

  private:
	SCP_vector<species_info> saved_species;
};

// Guards the exact syntax a mod writes, "$Thruster Flare:" in a +nocreate entry
// with nothing else in it -- which only parses because every option ahead of it
// is optional under +nocreate. Reordering the parse would break real tables
// silently, since an option read out of order is skipped rather than diagnosed.
TEST_F(ThrusterFlareTbmTest, NocreateEntryAddsAFlareToAnExistingSpecies)
{
	const int idx = species_info_lookup("ThrusterFlareTestSpecies");
	ASSERT_GE(idx, 0);

	const auto& flare = Species_info[idx].thruster_flare;
	EXPECT_TRUE(flare.enabled) << "the block was skipped entirely";
	EXPECT_FLOAT_EQ(flare.intensity, 6.0f);
	EXPECT_FLOAT_EQ(flare.afterburner_intensity, 15.0f);
	EXPECT_NEAR(flare.color.xyz.x, 170.0f / 255.0f, 1e-4f);
	EXPECT_NEAR(flare.color.xyz.y, 205.0f / 255.0f, 1e-4f);
	EXPECT_NEAR(flare.color.xyz.z, 255.0f / 255.0f, 1e-4f);

	// The block alone switches the flare on. Its fields keep the defaults of the struct.
	const int bare_idx = species_info_lookup("ThrusterFlareDefaultsSpecies");
	ASSERT_GE(bare_idx, 0);
	const auto& bare = Species_info[bare_idx].thruster_flare;
	const thruster_flare_info defaults;
	EXPECT_TRUE(bare.enabled);
	EXPECT_FLOAT_EQ(bare.intensity, defaults.intensity);
	EXPECT_FLOAT_EQ(bare.afterburner_intensity, defaults.afterburner_intensity);
}

// ---- +override in a *-lens.tbm ----

class LensFlareOverrideTbmTest : public test::FSTestFixture {
  public:
	LensFlareOverrideTbmTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("graphics");
		pushModDir("lens_flare");
		pushModDir("override");
	}

	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		lens_flare_init();
	}

	void TearDown() override
	{
		lens_flare_close();
		test::FSTestFixture::TearDown();
	}
};

TEST_F(LensFlareOverrideTbmTest, OverrideKeepsEverythingItDoesNotMention)
{
	const int idx = lens_flare_lookup("angenieux_100mm");
	ASSERT_GE(idx, 0);
	const lens_system* ls = lens_flare_get_system(idx);
	ASSERT_NE(ls, nullptr);

	// what the tbm set
	EXPECT_FLOAT_EQ(ls->anamorphic.squeeze, 2.0f);
	EXPECT_TRUE(ls->keep_sun_bitmap);
	EXPECT_FLOAT_EQ(ls->intensity, 0.75f);

	// the values of the shipped table
	EXPECT_FLOAT_EQ(ls->entrance_radius, 22.0f);
	EXPECT_FLOAT_EQ(ls->aperture_radius, 16.0f);
	EXPECT_FLOAT_EQ(ls->sensor_width, 36.0f);
	EXPECT_FLOAT_EQ(ls->aperture.rotation, 15.0f);
	EXPECT_EQ(ls->max_ghosts, 48);
	EXPECT_GT(ls->surfaces.size(), 8u) << "the override dropped the prescription it never touched";
	EXPECT_FALSE(ls->ghosts.empty());

	// An +override changes the tabled value, and is not one of the lens_overrides
	EXPECT_EQ(lens_flare_resolve_settings(idx, lens_flare_overrides()).aperture, ls->aperture);
}

TEST_F(LensFlareOverrideTbmTest, OverridingTheStackReplacesItEntirely)
{
	const int idx = lens_flare_lookup("tessar_50mm");
	ASSERT_GE(idx, 0);
	const lens_system* ls = lens_flare_get_system(idx);
	ASSERT_NE(ls, nullptr);

	ASSERT_EQ(ls->surfaces.size(), 3u) << "the tbm's stack was merged into the shipped one instead of replacing it";
	EXPECT_FLOAT_EQ(ls->surfaces[0].radius, 60.0f);
	EXPECT_FLOAT_EQ(ls->surfaces[0].abbe, 55.0f);
	EXPECT_TRUE(ls->surfaces[1].is_stop);
	EXPECT_FLOAT_EQ(ls->surfaces[2].radius, -60.0f);

	// The other options stay, and the ghosts come from the new prescription
	EXPECT_FLOAT_EQ(ls->entrance_radius, 7.0f);
	EXPECT_GT(ls->efl, 0.0f);
	EXPECT_FALSE(ls->ghosts.empty());
}

TEST_F(LensFlareOverrideTbmTest, WithoutOverrideTheLensIsReplacedOutright)
{
	const int idx = lens_flare_lookup("kodak_100mm");
	ASSERT_GE(idx, 0);
	const lens_system* ls = lens_flare_get_system(idx);
	ASSERT_NE(ls, nullptr);

	EXPECT_EQ(ls->surfaces.size(), 3u);
	EXPECT_FLOAT_EQ(ls->entrance_radius, 11.0f);
	// The shipped kodak_100mm sets these
	const lens_system defaults;
	EXPECT_EQ(ls->aperture, defaults.aperture);
	EXPECT_EQ(ls->max_ghosts, defaults.max_ghosts);
}

// ---- diagnostics for duplicate lens names ----

// Each test reads the data directory of its own name, see FSTestFixture.
class LensFlareTableWarningTest : public test::FSTestFixture {
  public:
	LensFlareTableWarningTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("graphics");
		pushModDir("lens_flare");
	}

	void TearDown() override
	{
		// The exception leaves parse_modular_table() before it can clear this
		Parsing_modular_table = false;
		lens_flare_close();
		test::FSTestFixture::TearDown();
	}
};

TEST_F(LensFlareTableWarningTest, partial_entry_without_override)
{
	DEBUG_TEST();

	ASSERT_THROW(lens_flare_init(), os::dialogs::WarningException);
}

// Without $Lens Stack End, the parser must not read the next lens as a part of this one.
TEST_F(LensFlareTableWarningTest, unclosed_stack)
{
	DEBUG_TEST();

	ASSERT_THROW(lens_flare_init(), os::dialogs::WarningException);
}
