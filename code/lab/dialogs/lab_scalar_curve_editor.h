#pragma once

#include "model/scalar_curve.h"

// The edit state of the curve editor for one scalar
struct scalar_curve_state {
	bool initialized = false;
	scalar_curve::Curve curve;
	texture_scalar applied;		// the scalar that the editor made or read last; a different one comes from outside
	int selected = -1;			// the selected point, or -1
	int preset = 0;
	bool snap_time = true;		// put the points on the steps of the pattern
	bool snap_value = true;		// put the points on the values of the letters
	bool snippet_active = false;	// the user types in the text box
	SCP_string snippet;
	SCP_string error;
};

// Show a curve editor for a scalar. The editor makes the pattern of the scalar from the curve.
// Returns true if the user changed the scalar.
bool build_scalar_curve_editor(const char* id, texture_scalar& scalar, scalar_curve_state& state);
