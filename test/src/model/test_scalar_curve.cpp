#include <gtest/gtest.h>

#include "model/scalar_curve.h"

using scalar_curve::evaluate;
using scalar_curve::from_pattern;
using scalar_curve::from_snippet;
using scalar_curve::Interp;
using scalar_curve::make_preset;
using scalar_curve::MAX_STEPS;
using scalar_curve::MAX_VALUE;
using scalar_curve::normalize;
using scalar_curve::Preset;
using scalar_curve::preset_name;
using scalar_curve::step_count;
using scalar_curve::to_pattern;
using scalar_curve::to_snippet;

// the engine has a class Curve too
using ScalarCurve = scalar_curve::Curve;

namespace {

// a pattern of random letters that is the same for each run
SCP_string random_pattern(int length, unsigned seed)
{
	SCP_string pattern;
	for (int i = 0; i < length; i++) {
		seed = seed * 1103515245u + 12345u;
		pattern += static_cast<char>('a' + (seed >> 16) % 26);
	}
	return pattern;
}

} // namespace

TEST(ScalarCurveTest, PatternRoundTrip)
{
	const SCP_string patterns[] = {
		"m",
		"az",
		"abcdefghijklmnopqrstuvwxyz",
		"zyxwvutsrqponmlkjihgfedcba",
		"mmmmmmmmmmaaaaaaaaaazzzzzzzzzz",
		"mmnmmommommnonmmonqnmmo",
		"acegikmoqsuwy",
		random_pattern(500, 1),
		random_pattern(MAX_STEPS, 7),
	};

	for (bool loop : { true, false }) {
		for (float fps : { 1.0f, 10.0f, 24.0f, 60.0f, 144.0f }) {
			for (const auto& pattern : patterns) {
				ScalarCurve curve = from_pattern(pattern, fps, loop);
				EXPECT_EQ(to_pattern(curve), pattern) << "fps " << fps << ", loop " << loop;
			}
		}
	}
}

TEST(ScalarCurveTest, LinearPatternNeedsFewPoints)
{
	// a ramp from 'a' to 'z' and back to 'a' is two linear segments
	ScalarCurve curve = from_pattern("abcdefghijklmnopqrstuvwxyzyxwvutsrqponmlkjihgfedcb", 60.0f);
	EXPECT_EQ(curve.points.size(), 2u);

	// a constant pattern is one point
	EXPECT_EQ(from_pattern(SCP_string(300, 'm'), 60.0f).points.size(), 1u);
}

TEST(ScalarCurveTest, PresetsMakeExpectedPatterns)
{
	EXPECT_EQ(to_pattern(make_preset(Preset::Constant, 1.0f, 10.0f)), "mmmmmmmmmm");
	EXPECT_EQ(to_pattern(make_preset(Preset::Blink, 1.0f, 10.0f)), "mmmmmaaaaa");
	EXPECT_EQ(to_pattern(make_preset(Preset::RampUp, 1.0f, 12.0f)), "abcdefghijkl");
	EXPECT_EQ(to_pattern(make_preset(Preset::RampDown, 1.0f, 12.0f)), "mlkjihgfedcb");

	// the smooth presets follow the sine and the cosine closely
	for (auto preset : { Preset::Sine, Preset::Cosine }) {
		ScalarCurve curve = make_preset(preset, 2.0f, 60.0f);
		EXPECT_EQ(step_count(curve), 120);
		for (int i = 0; i < 120; i++) {
			const float angle = PI2 * i / 120.0f;
			const float expected = (preset == Preset::Sine) ? 0.5f + 0.5f * sinf(angle) : 0.5f - 0.5f * cosf(angle);
			EXPECT_NEAR(evaluate(curve, i / 60.0f), expected, 0.02f) << preset_name(preset) << " step " << i;
		}
	}
}

TEST(ScalarCurveTest, EvaluateWrapsAndInterpolates)
{
	ScalarCurve curve;
	curve.duration = 2.0f;
	curve.points = { { 0.0f, 0.0f, Interp::Linear }, { 1.0f, 1.0f, Interp::Step } };

	EXPECT_FLOAT_EQ(evaluate(curve, 0.5f), 0.5f);
	EXPECT_FLOAT_EQ(evaluate(curve, 1.5f), 1.0f);
	EXPECT_FLOAT_EQ(evaluate(curve, 2.5f), 0.5f);
	EXPECT_FLOAT_EQ(evaluate(curve, -0.5f), 1.0f);
}

TEST(ScalarCurveTest, SnippetRoundTrip)
{
	texture_scalar scalar;
	scalar.pattern = "abcxyz";
	scalar.fps = 30.0f;

	const SCP_string snippet = to_snippet(scalar);
	EXPECT_EQ(snippet, "+Scalar: abcxyz\n+FPS: 30");

	texture_scalar read;
	SCP_string error;
	ASSERT_TRUE(from_snippet(snippet.c_str(), read, error)) << error;
	EXPECT_EQ(read.pattern, "abcxyz");
	EXPECT_FLOAT_EQ(read.fps, 30.0f);

	// case and white space are accepted; keys that are missing get their defaults, as in a .mat file
	read.fps = 12.5f;
	read.loop = false;
	ASSERT_TRUE(from_snippet("  +scalar:  MMNNoo  \r\n", read, error)) << error;
	EXPECT_EQ(read.pattern, "mmnnoo");
	EXPECT_FLOAT_EQ(read.fps, texture_scalar::DEFAULT_FPS);
	EXPECT_TRUE(read.loop);

	// a pattern alone is accepted, and the other settings do not change
	read.fps = 12.5f;
	read.loop = false;
	ASSERT_TRUE(from_snippet("abc", read, error)) << error;
	EXPECT_EQ(read.pattern, "abc");
	EXPECT_FLOAT_EQ(read.fps, 12.5f);
	EXPECT_FALSE(read.loop);

	// a scalar that plays one time
	read.fps = 10.0f;
	EXPECT_EQ(to_snippet(read), "+Scalar: abc\n+FPS: 10\n+Loop: no");
	texture_scalar once;
	ASSERT_TRUE(from_snippet(to_snippet(read).c_str(), once, error)) << error;
	EXPECT_FALSE(once.loop);
	ASSERT_TRUE(from_snippet("+Scalar: abc\n+Loop: yes", once, error)) << error;
	EXPECT_TRUE(once.loop);
	EXPECT_FALSE(from_snippet("+Scalar: abc\n+Loop: maybe", once, error));

	// a scalar that waits for a trigger
	read.autostart = false;
	EXPECT_EQ(to_snippet(read), "+Scalar: abc\n+FPS: 10\n+Loop: no\n+Autostart: no");
	texture_scalar waiting;
	ASSERT_TRUE(from_snippet(to_snippet(read).c_str(), waiting, error)) << error;
	EXPECT_FALSE(waiting.autostart);
	ASSERT_TRUE(from_snippet("+Scalar: abc", waiting, error)) << error;
	EXPECT_TRUE(waiting.autostart);
	EXPECT_FALSE(from_snippet("+Scalar: abc\n+Autostart: maybe", waiting, error));

	// a text that is not valid does not change the scalar
	EXPECT_FALSE(from_snippet("+Scalar: ab1c", read, error));
	EXPECT_FALSE(error.empty());
	EXPECT_FALSE(from_snippet("+Scalar: abc\n+FPS: 0", read, error));
	EXPECT_FALSE(from_snippet("+Scalar: abc\n+FPS: fast", read, error));
	EXPECT_EQ(read.pattern, "abc");

	// an inactive scalar has no snippet
	EXPECT_EQ(to_snippet(texture_scalar()), "");
}

TEST(ScalarCurveTest, NormalizeKeepsCurveValid)
{
	ScalarCurve curve;
	curve.duration = 100000.0f;
	curve.fps = 60.0f;
	curve.points = { { 3.0f, 5.0f, Interp::Linear }, { 1.0f, -1.0f, Interp::Linear } };
	normalize(curve);

	EXPECT_EQ(step_count(curve), MAX_STEPS);
	EXPECT_FLOAT_EQ(curve.points[0].time, 0.0f);
	EXPECT_FLOAT_EQ(curve.points[0].value, 0.0f);
	EXPECT_FLOAT_EQ(curve.points[1].time, 3.0f);
	EXPECT_FLOAT_EQ(curve.points[1].value, MAX_VALUE);
}

TEST(ScalarCurveTest, NoAutostartHoldsFirstValue)
{
	texture_scalar scalar;
	scalar.pattern = "maz";
	scalar.fps = 10.0f;
	scalar.autostart = false;

	for (bool loop : { true, false }) {
		scalar.loop = loop;
		EXPECT_FLOAT_EQ(scalar.Evaluate(0), 1.0f);
		EXPECT_FLOAT_EQ(scalar.Evaluate(150), 1.0f);
		EXPECT_FLOAT_EQ(scalar.Evaluate(100000), 1.0f);

		// a trigger starts the pattern
		EXPECT_FLOAT_EQ(scalar.Evaluate(150, true), 0.0f);
		EXPECT_FLOAT_EQ(scalar.Evaluate(250, true), MAX_VALUE);
	}
}

TEST(ScalarCurveTest, NoLoopHoldsLastValue)
{
	texture_scalar scalar;
	scalar.pattern = "amz";
	scalar.fps = 10.0f;

	// the pattern repeats
	EXPECT_FLOAT_EQ(scalar.Evaluate(0), 0.0f);
	EXPECT_FLOAT_EQ(scalar.Evaluate(150), 1.0f);
	EXPECT_FLOAT_EQ(scalar.Evaluate(350), 0.0f);

	// the pattern plays one time and holds 'z'
	scalar.loop = false;
	EXPECT_FLOAT_EQ(scalar.Evaluate(150), 1.0f);
	EXPECT_FLOAT_EQ(scalar.Evaluate(250), MAX_VALUE);
	EXPECT_FLOAT_EQ(scalar.Evaluate(100000), MAX_VALUE);

	// a curve that does not loop holds the value of its last point
	ScalarCurve curve;
	curve.duration = 2.0f;
	curve.loop = false;
	curve.points = { { 0.0f, 0.0f, Interp::Linear }, { 1.0f, 1.0f, Interp::Linear } };
	EXPECT_FLOAT_EQ(evaluate(curve, 0.5f), 0.5f);
	EXPECT_FLOAT_EQ(evaluate(curve, 1.5f), 1.0f);
	EXPECT_FLOAT_EQ(evaluate(curve, 5.0f), 1.0f);

	// the same curve that loops goes back to the first value
	curve.loop = true;
	EXPECT_FLOAT_EQ(evaluate(curve, 1.5f), 0.5f);
}
