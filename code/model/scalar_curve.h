#pragma once

#include "globalincs/pstypes.h"
#include "model/model.h"

// A curve that an editor converts to the pattern of a texture_scalar. The curve covers one cycle of the pattern.
// Each point starts a segment, and the segment ends at the next point. If the curve loops, the last segment ends
// at the time "duration" with the value of the first point, because the pattern repeats. If the curve does not
// loop, the last point holds its value.
namespace scalar_curve {

// the largest value that a letter of a pattern can give ('z')
constexpr float MAX_VALUE = 25.0f / 12.0f;

// the largest number of letters in a pattern that the editor makes
constexpr int MAX_STEPS = 4096;

enum class Interp { Linear, Step, Smooth };

struct Point {
	float time = 0.0f;		// in seconds, from 0 to the duration
	float value = 1.0f;		// from 0 to MAX_VALUE
	Interp interp = Interp::Linear;	// how the segment that starts at this point changes
};

struct Curve {
	float duration = 1.0f;	// in seconds
	float fps = texture_scalar::DEFAULT_FPS;
	bool loop = true;
	SCP_vector<Point> points;	// sorted by time; the first point is at time 0
};

enum class Preset { Constant, Sine, Cosine, RampUp, RampDown, Blink };
constexpr int NUM_PRESETS = 6;
const char* preset_name(Preset preset);

// Make the curve of a preset. One cycle of the preset fills the duration.
Curve make_preset(Preset preset, float duration, float fps);

// The number of letters in the pattern of the curve
int step_count(const Curve& curve);

// The value of the curve at a time in seconds. If the curve loops, the time wraps at the duration.
float evaluate(const Curve& curve, float time);

// The letter that is nearest to a value
char value_to_letter(float value);

// Sort the points, put the first point at time 0, and keep all points in the range of the curve
void normalize(Curve& curve);

// Make the pattern of the curve: one letter for each step of 1/fps seconds
SCP_string to_pattern(const Curve& curve);

// Make a curve that gives the pattern again. The function makes as few linear segments as it can.
Curve from_pattern(const SCP_string& pattern, float fps, bool loop = true);

// The lines that a .mat file needs for the scalar
SCP_string to_snippet(const texture_scalar& scalar);

// Read the lines that to_snippet makes. Returns false and sets error if the text is not valid. A text with both a
// pattern and a curve of curves.tbl is not valid.
// A key that the text does not have gets its default value, as in a .mat file. A text with only a pattern
// changes only the pattern.
bool from_snippet(const char* text, texture_scalar& scalar, SCP_string& error);

} // namespace scalar_curve
