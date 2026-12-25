#include "model/scalar_curve.h"

#include "math/curve.h"
#include "parse/parselo.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace scalar_curve {

namespace {

// A point of the curve. Index k can be out of the range of the points. If the curve loops, the point then comes
// from an earlier or later cycle, and its time moves by whole durations. If not, the first point comes before the
// points, and the last point at the time "duration" comes after them.
Point cycle_point(const Curve& curve, int k)
{
	const int n = static_cast<int>(curve.points.size());
	if (!curve.loop) {
		if (k < 0)
			return curve.points.front();
		if (k >= n) {
			Point p = curve.points.back();
			p.time = curve.duration;
			return p;
		}
		return curve.points[k];
	}

	int cycle = (k >= 0) ? k / n : -((-k + n - 1) / n);
	Point p = curve.points[k - cycle * n];
	p.time += cycle * curve.duration;
	return p;
}

float lerp_segment(const Point& p0, const Point& p1, float time)
{
	const float h = p1.time - p0.time;
	if (h <= 0.0f)
		return p0.value;
	return p0.value + (p1.value - p0.value) * ((time - p0.time) / h);
}

// The value in the segment from p0 to p1. pm is the point before p0, and p2 is the point after p1.
float segment_value(const Point& pm, const Point& p0, const Point& p1, const Point& p2, float time)
{
	switch (p0.interp) {
	case Interp::Step:
		return p0.value;

	case Interp::Smooth: {
		// a Catmull-Rom spline for points that are not evenly spaced
		const float h = p1.time - p0.time;
		if (h <= 0.0f)
			return p0.value;

		auto slope = [](const Point& a, const Point& b) {
			const float dt = b.time - a.time;
			return (dt > 0.0f) ? (b.value - a.value) / dt : 0.0f;
		};
		const float m0 = slope(pm, p1);
		const float m1 = slope(p0, p2);

		const float s = (time - p0.time) / h;
		const float s2 = s * s;
		const float s3 = s2 * s;
		const float value = (2.0f * s3 - 3.0f * s2 + 1.0f) * p0.value + (s3 - 2.0f * s2 + s) * h * m0 + (-2.0f * s3 + 3.0f * s2) * p1.value + (s3 - s2) * h * m1;
		return std::max(0.0f, std::min(value, MAX_VALUE));
	}

	case Interp::Linear:
	default:
		return lerp_segment(p0, p1, time);
	}
}

float step_time(int step, float fps)
{
	return static_cast<float>(step) / fps;
}

} // namespace

const char* preset_name(Preset preset)
{
	switch (preset) {
	case Preset::Constant:
		return "Constant";
	case Preset::Sine:
		return "Sine";
	case Preset::Cosine:
		return "Cosine";
	case Preset::RampUp:
		return "Ramp up";
	case Preset::RampDown:
		return "Ramp down";
	case Preset::Blink:
		return "Blink";
	default:
		return "";
	}
}

Curve make_preset(Preset preset, float duration, float fps)
{
	Curve curve;
	curve.duration = duration;
	curve.fps = fps;

	switch (preset) {
	case Preset::Sine:
	case Preset::Cosine: {
		// eight smooth points give a good approximation of one period
		constexpr int count = 8;
		for (int i = 0; i < count; i++) {
			const float angle = PI2 * i / count;
			const float value = (preset == Preset::Sine) ? 0.5f + 0.5f * sinf(angle) : 0.5f - 0.5f * cosf(angle);
			curve.points.push_back({ duration * i / count, value, Interp::Smooth });
		}
		break;
	}
	case Preset::RampUp:
		curve.points.push_back({ 0.0f, 0.0f, Interp::Linear });
		curve.points.push_back({ duration, 1.0f, Interp::Linear });
		break;
	case Preset::RampDown:
		curve.points.push_back({ 0.0f, 1.0f, Interp::Linear });
		curve.points.push_back({ duration, 0.0f, Interp::Linear });
		break;
	case Preset::Blink:
		curve.points.push_back({ 0.0f, 1.0f, Interp::Step });
		curve.points.push_back({ duration * 0.5f, 0.0f, Interp::Step });
		break;
	case Preset::Constant:
	default:
		curve.points.push_back({ 0.0f, 1.0f, Interp::Linear });
		break;
	}

	normalize(curve);
	return curve;
}

int step_count(const Curve& curve)
{
	const int steps = static_cast<int>(std::lround(curve.duration * curve.fps));
	return std::max(1, std::min(steps, MAX_STEPS));
}

float evaluate(const Curve& curve, float time)
{
	if (curve.points.empty() || curve.duration <= 0.0f)
		return 1.0f;

	if (curve.loop) {
		time = fmodf(time, curve.duration);
		if (time < 0.0f)
			time += curve.duration;
	} else if (time >= curve.duration) {
		return curve.points.back().value;
	}

	// the segment that holds the time starts at the last point that is not after the time
	auto it = std::upper_bound(curve.points.begin(), curve.points.end(), time, [](float t, const Point& p) { return t < p.time; });
	const int i = std::max(0, static_cast<int>(it - curve.points.begin()) - 1);

	// a curve that does not loop holds the value of its last point
	if (!curve.loop && i == static_cast<int>(curve.points.size()) - 1)
		return curve.points.back().value;

	return segment_value(cycle_point(curve, i - 1), cycle_point(curve, i), cycle_point(curve, i + 1), cycle_point(curve, i + 2), time);
}

char value_to_letter(float value)
{
	const int letter = static_cast<int>(floorf(value * 12.0f + 0.5f));
	return static_cast<char>('a' + std::max(0, std::min(letter, 25)));
}

void normalize(Curve& curve)
{
	if (!(curve.fps > 0.0f))
		curve.fps = texture_scalar::DEFAULT_FPS;

	// the pattern has at least one letter and at most MAX_STEPS letters
	curve.duration = std::max(1.0f / curve.fps, std::min(curve.duration, MAX_STEPS / curve.fps));

	if (curve.points.empty())
		curve.points.push_back({ 0.0f, 1.0f, Interp::Linear });

	for (auto& p : curve.points) {
		p.time = std::max(0.0f, std::min(p.time, curve.duration));
		p.value = std::max(0.0f, std::min(p.value, MAX_VALUE));
	}
	std::stable_sort(curve.points.begin(), curve.points.end(), [](const Point& a, const Point& b) { return a.time < b.time; });
	curve.points.front().time = 0.0f;
}

SCP_string to_pattern(const Curve& curve)
{
	const int steps = step_count(curve);
	SCP_string pattern;
	pattern.reserve(steps);

	for (int i = 0; i < steps; i++)
		pattern += value_to_letter(evaluate(curve, step_time(i, curve.fps)));

	return pattern;
}

Curve from_pattern(const SCP_string& pattern, float fps, bool loop)
{
	Curve curve;
	curve.fps = (fps > 0.0f) ? fps : texture_scalar::DEFAULT_FPS;
	curve.loop = loop;

	const int steps = static_cast<int>(pattern.size());
	if (steps == 0) {
		curve.points.push_back({ 0.0f, 1.0f, Interp::Linear });
		return curve;
	}

	// to_pattern must find the same times, so the duration and the point times use the same division
	curve.duration = step_time(steps, curve.fps);

	// the step after the last one is the first one again, because the pattern repeats
	auto letter = [&](int step) { return pattern[step % steps]; };
	auto point = [&](int step) { return Point{ step_time(step, curve.fps), texture_scalar::LetterValue(letter(step)), Interp::Linear }; };

	// a linear segment from step s to step e must give the letters of all steps between them
	auto fits = [&](int s, int e) {
		const Point p0 = point(s);
		const Point p1 = point(e);
		for (int k = s + 1; k < e; k++) {
			if (value_to_letter(lerp_segment(p0, p1, step_time(k, curve.fps))) != letter(k))
				return false;
		}
		return true;
	};

	// a pattern that loops ends with a segment to the first step again; a pattern that does not loop ends with
	// a point at its last step, which holds its value
	const int last = loop ? steps : steps - 1;
	int s = 0;
	while (s < last) {
		int e = s + 1;
		while (e + 1 <= last && fits(s, e + 1))
			e++;
		curve.points.push_back(point(s));
		s = e;
	}
	if (!loop)
		curve.points.push_back(point(last));

	return curve;
}

SCP_string to_snippet(const texture_scalar& scalar)
{
	if (!scalar.IsActive())
		return "";

	SCP_string text;
	char number[32];
	if (scalar.IsCurve()) {
		text = "+Curve: " + Curves[scalar.curve].name + "\n";
		snprintf(number, sizeof(number), "%g", scalar.duration);
		text += "+Duration: ";
	} else {
		text = "+Scalar: " + scalar.pattern + "\n";
		if (scalar.fps == floorf(scalar.fps))
			snprintf(number, sizeof(number), "%d", static_cast<int>(scalar.fps));
		else
			snprintf(number, sizeof(number), "%g", scalar.fps);
		text += "+FPS: ";
	}
	text += number;

	if (!scalar.loop)
		text += "\n+Loop: no";
	if (!scalar.autostart)
		text += "\n+Autostart: no";

	return text;
}

bool from_snippet(const char* text, texture_scalar& scalar, SCP_string& error)
{
	SCP_string source = text;

	// find a key without regard to case; returns the rest of its line
	auto find_value = [&](const char* key, SCP_string& value) {
		SCP_string lower = source;
		std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)tolower(c); });
		SCP_string lower_key = key;
		std::transform(lower_key.begin(), lower_key.end(), lower_key.begin(), [](unsigned char c) { return (char)tolower(c); });

		auto pos = lower.find(lower_key);
		if (pos == SCP_string::npos)
			return false;

		auto start = pos + lower_key.size();
		auto end = source.find_first_of("\r\n", start);
		value = source.substr(start, (end == SCP_string::npos) ? SCP_string::npos : end - start);
		return true;
	};

	auto trim = [](SCP_string& value) {
		auto first = value.find_first_not_of(" \t\r\n");
		auto last = value.find_last_not_of(" \t\r\n");
		value = (first == SCP_string::npos) ? SCP_string() : value.substr(first, last - first + 1);
	};

	// read an optional number that must be greater than zero
	auto read_positive = [&](const char* key, float& value) {
		SCP_string number;
		if (!find_value(key, number))
			return true;
		trim(number);
		char* end = nullptr;
		const float result = strtof(number.c_str(), &end);
		return end != number.c_str() && *end == '\0' && std::isfinite(result) && (value = result) > 0.0f;
	};

	texture_scalar result = scalar;
	SCP_string pattern;
	SCP_string curve_name;
	const bool has_pattern = find_value("+Scalar:", pattern);
	const bool has_curve = find_value("+Curve:", curve_name);
	if (has_pattern && has_curve) {
		error = "Use +Scalar or +Curve, but not both.";
		return false;
	}

	if (has_curve) {
		result = texture_scalar();
		trim(curve_name);
		result.curve = curve_get_by_name(curve_name);
		if (!result.IsCurve()) {
			error = "curves.tbl does not define the curve '" + curve_name + "'.";
			return false;
		}
		if (!read_positive("+Duration:", result.duration)) {
			error = "+Duration must be a number greater than zero.";
			return false;
		}
	} else {
		// a text without the key is a pattern alone, and the other settings do not change
		if (has_pattern)
			result = texture_scalar();
		else
			pattern = source;
		trim(pattern);
		std::transform(pattern.begin(), pattern.end(), pattern.begin(), [](unsigned char c) { return (char)tolower(c); });

		if (pattern.empty() || !std::all_of(pattern.begin(), pattern.end(), [](char c) { return c >= 'a' && c <= 'z'; })) {
			error = "The pattern must contain only the letters a to z.";
			return false;
		}
		if (static_cast<int>(pattern.size()) > MAX_STEPS) {
			error = "The pattern must not have more than " + std::to_string(MAX_STEPS) + " letters.";
			return false;
		}
		result.pattern = pattern;
		result.curve = -1;

		if (!read_positive("+FPS:", result.fps)) {
			error = "+FPS must be a number greater than zero.";
			return false;
		}
	}

	SCP_string loop_text;
	if (find_value("+Loop:", loop_text)) {
		trim(loop_text);
		if (loop_text.empty() || !parse_boolean(loop_text.c_str(), &result.loop)) {
			error = "+Loop must be yes or no.";
			return false;
		}
	}

	SCP_string autostart_text;
	if (find_value("+Autostart:", autostart_text)) {
		trim(autostart_text);
		if (autostart_text.empty() || !parse_boolean(autostart_text.c_str(), &result.autostart)) {
			error = "+Autostart must be yes or no.";
			return false;
		}
	}

	scalar = std::move(result);
	error.clear();
	return true;
}

} // namespace scalar_curve
