#include "lab/dialogs/lab_scalar_curve_editor.h"

#include "imgui.h"
#include "implot.h"
#include "math/curve.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {

using scalar_curve::Interp;
using scalar_curve::Point;

const char* const Interp_names[] = { "Linear", "Step", "Smooth" };

// the number of samples of the line that shows the curve
constexpr int CURVE_SAMPLES = 256;

const ImVec4 Pattern_color(1.0f, 0.6f, 0.1f, 1.0f);
const ImVec4 Curve_color(0.4f, 0.7f, 1.0f, 1.0f);
const ImVec4 Normal_color(0.5f, 0.5f, 0.5f, 1.0f);
const ImVec4 Point_color(1.0f, 1.0f, 1.0f, 1.0f);
const ImVec4 Selected_color(1.0f, 1.0f, 0.2f, 1.0f);
const ImVec4 Error_color(1.0f, 0.4f, 0.4f, 1.0f);

// the text box keeps its text in an SCP_string, which grows when the user types
int snippet_resize_callback(ImGuiInputTextCallbackData* data)
{
	if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
		auto text = static_cast<SCP_string*>(data->UserData);
		text->resize(data->BufTextLen);
		data->Buf = text->data();
	}
	return 0;
}

float snap_time(const scalar_curve_state& state, float time)
{
	return state.snap_time ? roundf(time * state.curve.fps) / state.curve.fps : time;
}

float snap_value(const scalar_curve_state& state, float value)
{
	return state.snap_value ? roundf(value * 12.0f) / 12.0f : value;
}

// Keep a point between its neighbors, so that the points stay sorted. The first point stays at time 0.
void constrain_point(scalar_curve_state& state, int index)
{
	auto& points = state.curve.points;
	auto& p = points[index];

	if (index == 0) {
		p.time = 0.0f;
	} else {
		const float low = points[index - 1].time;
		const float high = (index + 1 < static_cast<int>(points.size())) ? points[index + 1].time : state.curve.duration;
		p.time = std::max(low, std::min(snap_time(state, p.time), high));
	}
	p.value = std::max(0.0f, std::min(snap_value(state, p.value), scalar_curve::MAX_VALUE));
}

void init_from_scalar(scalar_curve_state& state, const texture_scalar& scalar)
{
	if (scalar.IsActive() && !scalar.IsCurve()) {
		state.curve = scalar_curve::from_pattern(scalar.pattern, scalar.fps, scalar.loop);
	} else {
		state.curve = scalar_curve::make_preset(scalar_curve::Preset::Constant, 1.0f, texture_scalar::DEFAULT_FPS);
	}
	state.applied = scalar;
	state.selected = -1;
	state.error.clear();
	state.initialized = true;
}

// Read a snippet from the text box or the clipboard. Returns true if the scalar changed.
bool apply_snippet(scalar_curve_state& state, texture_scalar& scalar, const char* text)
{
	// a pattern alone keeps the settings of the curve
	texture_scalar result = scalar;
	result.fps = state.curve.fps;
	result.loop = state.curve.loop;
	if (!scalar_curve::from_snippet(text, result, state.error))
		return false;

	// a curve of curves.tbl does not change the points of the pattern editor
	if (!result.IsCurve()) {
		state.curve = scalar_curve::from_pattern(result.pattern, result.fps, result.loop);
		state.selected = -1;
	}
	scalar = result;
	return true;
}

// Show the plot with the curve, the pattern and the points. Returns true if the user changed the curve.
bool build_plot(scalar_curve_state& state)
{
	auto& curve = state.curve;
	bool changed = false;

	if (!ImPlot::BeginPlot("##scalar_curve", ImVec2(-1, 220), ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect | ImPlotFlags_NoLegend))
		return false;

	ImPlot::SetupAxes("Time (seconds)", "Value", ImPlotAxisFlags_Lock, ImPlotAxisFlags_Lock);
	ImPlot::SetupAxesLimits(0.0, curve.duration, -0.05, scalar_curve::MAX_VALUE + 0.05, ImPlotCond_Always);

	// the value 1 ('m') is the normal brightness
	ImPlotSpec normal_spec;
	normal_spec.LineColor = Normal_color;
	normal_spec.Flags = ImPlotInfLinesFlags_Horizontal;
	const double normal = 1.0;
	ImPlot::PlotInfLines("##normal", &normal, 1, normal_spec);

	// the pattern that the curve makes; the last step continues to the end of the cycle
	const SCP_string pattern = scalar_curve::to_pattern(curve);
	SCP_vector<float> xs(pattern.size() + 1);
	SCP_vector<float> ys(pattern.size() + 1);
	for (size_t i = 0; i < pattern.size(); i++) {
		xs[i] = static_cast<float>(i) / curve.fps;
		ys[i] = texture_scalar::LetterValue(pattern[i]);
	}
	xs.back() = curve.duration;
	ys.back() = ys[pattern.size() - 1];

	ImPlotSpec pattern_spec;
	pattern_spec.LineColor = Pattern_color;
	pattern_spec.LineWeight = 2.0f;
	ImPlot::PlotStairs("Pattern", xs.data(), ys.data(), static_cast<int>(xs.size()), pattern_spec);

	// the curve itself
	float curve_xs[CURVE_SAMPLES + 1];
	float curve_ys[CURVE_SAMPLES + 1];
	for (int i = 0; i <= CURVE_SAMPLES; i++) {
		curve_xs[i] = curve.duration * i / CURVE_SAMPLES;
		curve_ys[i] = scalar_curve::evaluate(curve, std::min(curve_xs[i], std::nextafter(curve.duration, 0.0f)));
	}
	ImPlotSpec curve_spec;
	curve_spec.LineColor = Curve_color;
	ImPlot::PlotLine("Curve", curve_xs, curve_ys, CURVE_SAMPLES + 1, curve_spec);

	// the points; the user drags them, right-clicks one to remove it, and double-clicks the plot to add one
	bool any_hovered = false;
	int remove = -1;
	for (int i = 0; i < static_cast<int>(curve.points.size()); i++) {
		auto& p = curve.points[i];
		double x = p.time;
		double y = p.value;
		bool clicked = false;
		bool hovered = false;
		bool held = false;

		if (ImPlot::DragPoint(i, &x, &y, (i == state.selected) ? Selected_color : Point_color, 5.0f, ImPlotDragToolFlags_Delayed, &clicked, &hovered, &held)) {
			p.time = static_cast<float>(x);
			p.value = static_cast<float>(y);
			constrain_point(state, i);
			changed = true;
		}

		if (clicked || held)
			state.selected = i;
		if (hovered) {
			any_hovered = true;
			if (i > 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
				remove = i;
		}
	}

	if (remove > 0) {
		curve.points.erase(curve.points.begin() + remove);
		state.selected = -1;
		changed = true;
	} else if (!any_hovered && ImPlot::IsPlotHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
		const ImPlotPoint mouse = ImPlot::GetPlotMousePos();
		Point p;
		p.time = std::max(0.0f, std::min(snap_time(state, static_cast<float>(mouse.x)), curve.duration));
		p.value = std::max(0.0f, std::min(snap_value(state, static_cast<float>(mouse.y)), scalar_curve::MAX_VALUE));

		// the new point is after all points at its time, and its segment changes as the segment that it splits
		auto it = std::upper_bound(curve.points.begin(), curve.points.end(), p.time, [](float t, const Point& q) { return t < q.time; });
		if (it != curve.points.begin())
			p.interp = std::prev(it)->interp;
		state.selected = static_cast<int>(curve.points.insert(it, p) - curve.points.begin());
		changed = true;
	}

	ImPlot::EndPlot();
	return changed;
}

// Show the fields of the selected point. Returns true if the user changed the point.
bool build_point_editor(scalar_curve_state& state)
{
	auto& points = state.curve.points;
	if (state.selected < 0 || state.selected >= static_cast<int>(points.size()))
		return false;

	bool changed = false;
	const int i = state.selected;
	auto& p = points[i];

	ImGui::Text("Point %d", i + 1);

	ImGui::BeginDisabled(i == 0);
	if (ImGui::DragFloat("Time (seconds)", &p.time, 0.01f, 0.0f, state.curve.duration, "%.3f")) {
		constrain_point(state, i);
		changed = true;
	}
	ImGui::EndDisabled();

	if (ImGui::DragFloat("Value", &p.value, 0.01f, 0.0f, scalar_curve::MAX_VALUE, "%.3f")) {
		constrain_point(state, i);
		changed = true;
	}
	ImGui::SameLine();
	ImGui::Text("'%c'", scalar_curve::value_to_letter(p.value));

	int interp = static_cast<int>(p.interp);
	if (ImGui::Combo("Interpolation", &interp, Interp_names, IM_ARRAYSIZE(Interp_names))) {
		p.interp = static_cast<Interp>(interp);
		changed = true;
	}

	ImGui::BeginDisabled(i == 0);
	if (ImGui::Button("Remove point")) {
		points.erase(points.begin() + i);
		state.selected = -1;
		changed = true;
	}
	ImGui::EndDisabled();

	return changed;
}

// Inline curves of other tables have an internal name that starts with a semicolon. A .mat file cannot refer to them.
bool curve_has_table_name(const Curve& curve)
{
	return !curve.name.empty() && curve.name[0] != ';';
}

// The first curve that a .mat file can refer to, or -1
int first_table_curve()
{
	auto it = std::find_if(Curves.begin(), Curves.end(), curve_has_table_name);
	return it != Curves.end() ? static_cast<int>(it - Curves.begin()) : -1;
}

// Show the controls for a curve of curves.tbl. Returns true if the user changed the scalar.
bool build_table_curve_editor(texture_scalar& scalar)
{
	bool changed = false;

	if (ImGui::BeginCombo("Curve", Curves[scalar.curve].name.c_str())) {
		for (int i = 0; i < static_cast<int>(Curves.size()); i++) {
			if (curve_has_table_name(Curves[i]) && ImGui::Selectable(Curves[i].name.c_str(), i == scalar.curve)) {
				scalar.curve = i;
				changed = true;
			}
		}
		ImGui::EndCombo();
	}

	if (ImGui::DragFloat("Duration (seconds)", &scalar.duration, 0.01f, 0.01f, 3600.0f, "%.2f")) {
		scalar.duration = std::max(scalar.duration, 0.01f);
		changed = true;
	}

	changed |= ImGui::Checkbox("Loop", &scalar.loop);
	ImGui::SameLine();
	ImGui::TextDisabled(scalar.loop ? "(the curve repeats)" : "(the curve plays one time and holds its last value)");

	changed |= ImGui::Checkbox("Autostart", &scalar.autostart);
	ImGui::SameLine();
	ImGui::TextDisabled(scalar.autostart ? "(the curve starts with the object or the material)" : "(the curve holds its first value until a trigger starts it)");

	// one cycle of the curve; without the loop, the last sample shows the value at the end
	texture_scalar cycle = scalar;
	cycle.duration = 1.0f;
	cycle.loop = false;
	cycle.autostart = true;
	float samples[CURVE_SAMPLES];
	for (int i = 0; i < CURVE_SAMPLES; i++)
		samples[i] = cycle.Evaluate(i * 1000 / (CURVE_SAMPLES - 1));
	ImGui::PlotLines("##table_curve", samples, CURVE_SAMPLES, 0, nullptr, 0.0f, std::max(1.0f, *std::max_element(std::begin(samples), std::end(samples))), ImVec2(-1, 120));

	return changed;
}

} // namespace

bool build_scalar_curve_editor(const char* id, texture_scalar& scalar, scalar_curve_state& state)
{
	// a scalar that changed outside of the editor, for example by a reset, starts a new curve
	if (!state.initialized || (scalar.IsActive() && (scalar.pattern != state.applied.pattern || scalar.fps != state.applied.fps || scalar.loop != state.applied.loop || scalar.curve != state.applied.curve)))
		init_from_scalar(state, scalar);

	ImGui::PushID(id);
	auto& curve = state.curve;
	bool changed = false;
	bool curve_changed = false;

	// a scalar has a pattern or a curve of curves.tbl, but not both, so a new type removes the old value
	enum { TYPE_NONE, TYPE_PATTERN, TYPE_CURVE };
	const int table_curve = first_table_curve();
	int type = scalar.IsCurve() ? TYPE_CURVE : (scalar.IsActive() ? TYPE_PATTERN : TYPE_NONE);
	if (ImGui::Combo("Animation", &type, "None\0Pattern\0Curve from curves.tbl\0")) {
		scalar = texture_scalar();
		if (type == TYPE_PATTERN)
			curve_changed = true;
		else if (type == TYPE_CURVE)
			scalar.curve = table_curve;
		changed = true;
	}

	if (scalar.IsCurve()) {
		changed |= build_table_curve_editor(scalar);
	} else if (type == TYPE_PATTERN) {
		// a new duration stretches the curve
		float duration = curve.duration;
		if (ImGui::DragFloat("Duration (seconds)", &duration, 0.01f, 1.0f / curve.fps, scalar_curve::MAX_STEPS / curve.fps, "%.2f")) {
			duration = std::max(duration, 1.0f / curve.fps);
			const float scale = duration / curve.duration;
			for (auto& p : curve.points)
				p.time *= scale;
			curve.duration = duration;
			curve_changed = true;
		}

		if (ImGui::DragFloat("FPS", &curve.fps, 0.5f, 1.0f, 240.0f, "%.0f")) {
			curve.fps = std::max(curve.fps, 1.0f);
			curve_changed = true;
		}
		ImGui::SameLine();
		ImGui::TextDisabled("(%d steps)", scalar_curve::step_count(curve));

		if (ImGui::Checkbox("Loop", &curve.loop))
			curve_changed = true;
		ImGui::SameLine();
		ImGui::TextDisabled(curve.loop ? "(the pattern repeats)" : "(the pattern plays one time and holds its last value)");

		if (ImGui::Checkbox("Autostart", &scalar.autostart))
			changed = true;
		ImGui::SameLine();
		ImGui::TextDisabled(scalar.autostart ? "(the pattern starts with the object or the material)" : "(the pattern holds its first value until a trigger starts it)");

		ImGui::Combo("##preset", &state.preset, [](void*, int index) { return scalar_curve::preset_name(static_cast<scalar_curve::Preset>(index)); }, nullptr, scalar_curve::NUM_PRESETS);
		ImGui::SameLine();
		if (ImGui::Button("Apply preset")) {
			const bool loop = curve.loop;
			curve = scalar_curve::make_preset(static_cast<scalar_curve::Preset>(state.preset), curve.duration, curve.fps);
			curve.loop = loop;
			state.selected = -1;
			curve_changed = true;
		}

		ImGui::Checkbox("Snap to steps", &state.snap_time);
		ImGui::SameLine();
		ImGui::Checkbox("Snap to letters", &state.snap_value);

		curve_changed |= build_plot(state);
		ImGui::TextDisabled("Drag a point to move it. Double-click to add a point. Right-click a point to remove it.");

		curve_changed |= build_point_editor(state);
	}

	if (curve_changed) {
		scalar_curve::normalize(curve);
		if (state.selected >= static_cast<int>(curve.points.size()))
			state.selected = -1;
		scalar.pattern = scalar_curve::to_pattern(curve);
		scalar.fps = curve.fps;
		scalar.loop = curve.loop;
		state.error.clear();
		changed = true;
	}

	// the text box shows the lines for the .mat file; the user can also paste lines into it
	ImGui::SeparatorText("Table entry");
	if (!state.snippet_active)
		state.snippet = scalar_curve::to_snippet(scalar);

	ImGui::InputTextMultiline("##snippet", state.snippet.data(), state.snippet.capacity() + 1, ImVec2(-1, ImGui::GetTextLineHeight() * 5), ImGuiInputTextFlags_CallbackResize, snippet_resize_callback, &state.snippet);
	state.snippet_active = ImGui::IsItemActive();
	if (ImGui::IsItemDeactivatedAfterEdit())
		changed |= apply_snippet(state, scalar, state.snippet.c_str());

	ImGui::BeginDisabled(!scalar.IsActive());
	if (ImGui::Button("Copy")) {
		ImGui::SetClipboardText(scalar_curve::to_snippet(scalar).c_str());
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Paste")) {
		const char* clipboard = ImGui::GetClipboardText();
		if (clipboard != nullptr)
			changed |= apply_snippet(state, scalar, clipboard);
	}

	if (!state.error.empty())
		ImGui::TextColored(Error_color, "%s", state.error.c_str());

	state.applied = scalar;
	ImGui::PopID();
	return changed;
}
