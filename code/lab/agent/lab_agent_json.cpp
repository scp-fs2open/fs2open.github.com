#include "lab/agent/lab_agent_json.h"

#include "math/vecmat.h"

#include <cmath>

json_ptr string_to_json(const SCP_string& text)
{
	json_ptr result(json_stringn(text.c_str(), text.size()));
	if (result != nullptr) {
		return result;
	}

	SCP_string ascii = text;
	for (auto& c : ascii) {
		if (static_cast<unsigned char>(c) >= 128) {
			c = '?';
		}
	}
	return json_ptr(json_stringn(ascii.c_str(), ascii.size()));
}

json_ptr strings_to_json(const SCP_vector<SCP_string>& values)
{
	json_ptr result(json_array());
	for (const auto& value : values) {
		append_json(result.get(), string_to_json(value));
	}
	return result;
}

json_ptr vector_to_json(const vec3d& vector)
{
	json_ptr result(json_array());
	for (const float value : vector.a1d) {
		json_array_append_new(result.get(), json_real(value));
	}
	return result;
}

void set_json(json_t* object, const char* name, json_ptr value)
{
	json_object_set_new(object, name, value.release());
}

void set_string(json_t* object, const char* name, const SCP_string& value)
{
	set_json(object, name, string_to_json(value));
}

void set_bool(json_t* object, const char* name, bool value)
{
	json_object_set_new(object, name, json_boolean(value));
}

void set_integer(json_t* object, const char* name, int value)
{
	json_object_set_new(object, name, json_integer(value));
}

void set_number(json_t* object, const char* name, double value)
{
	json_object_set_new(object, name, std::isfinite(value) ? json_real(value) : json_null());
}

void append_json(json_t* array, json_ptr value)
{
	json_array_append_new(array, value.release());
}

SCP_string join_names(const SCP_vector<SCP_string>& names)
{
	SCP_string result;
	for (const auto& name : names) {
		if (!result.empty()) {
			result += ", ";
		}
		result += name;
	}
	return result;
}

json_t* LabAgentArgs::object(const char* name) const
{
	json_t* object = required(name);
	if (!json_is_object(object)) {
		fail(name, "an object");
	}
	return object;
}

SCP_string LabAgentArgs::string(const char* name) const
{
	const json_t* value = required(name);
	if (!json_is_string(value)) {
		fail(name, "a string");
	}
	return json_string_value(value);
}

bool LabAgentArgs::boolean(const char* name, bool default_value) const
{
	if (!has(name)) {
		return default_value;
	}
	const json_t* value = required(name);
	if (!json_is_boolean(value)) {
		fail(name, "true or false");
	}
	return json_is_true(value);
}

int LabAgentArgs::integer(const char* name, int min, int max) const
{
	const json_t* value = required(name);
	if (!json_is_integer(value) || json_integer_value(value) < min || json_integer_value(value) > max) {
		fail(name, "an integer from " + std::to_string(min) + " to " + std::to_string(max));
	}
	return static_cast<int>(json_integer_value(value));
}

float LabAgentArgs::number(const char* name) const
{
	const json_t* value = required(name);
	if (!json_is_number(value)) {
		fail(name, "a number");
	}
	return static_cast<float>(json_number_value(value));
}

vec3d LabAgentArgs::vector(const char* name) const
{
	const json_t* value = required(name);
	vec3d result = vmd_zero_vector;
	bool correct = json_is_array(value) && json_array_size(value) == 3;
	for (size_t i = 0; correct && i < 3; ++i) {
		const json_t* element = json_array_get(value, i);
		correct = json_is_number(element);
		result.a1d[i] = static_cast<float>(json_number_value(element));
	}
	if (!correct) {
		fail(name, "an array of three numbers");
	}
	return result;
}

json_t* LabAgentArgs::required(const char* name) const
{
	json_t* value = json_object_get(m_object, name);
	if (value == nullptr) {
		throw LabAgentError("The argument '" + SCP_string(name) + "' is necessary.");
	}
	return value;
}

void LabAgentArgs::fail(const char* name, const SCP_string& expected)
{
	throw LabAgentError("The argument '" + SCP_string(name) + "' must be " + expected + ".");
}
