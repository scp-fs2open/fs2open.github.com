#pragma once

#include "globalincs/pstypes.h"
#include "libs/jansson.h"

#include <memory>
#include <stdexcept>

using json_ptr = std::unique_ptr<json_t>;

// An error in a command. The message goes to the client.
class LabAgentError : public std::runtime_error {
  public:
	using std::runtime_error::runtime_error;
};

// ------------------------------------------------------------------------------------------------
// Output

// A string that is not correct UTF-8 cannot go into JSON. This function replaces the incorrect characters.
json_ptr string_to_json(const SCP_string& text);
json_ptr strings_to_json(const SCP_vector<SCP_string>& values);
json_ptr vector_to_json(const vec3d& vector);

void set_json(json_t* object, const char* name, json_ptr value);
void set_string(json_t* object, const char* name, const SCP_string& value);
void set_bool(json_t* object, const char* name, bool value);
void set_integer(json_t* object, const char* name, int value);
// Writes null for a value that is not finite
void set_number(json_t* object, const char* name, double value);

void append_json(json_t* array, json_ptr value);

// ------------------------------------------------------------------------------------------------
// Input

// The names that a client can use for the values of a type
template <typename T>
using LabAgentChoices = SCP_vector<std::pair<const char*, T>>;

SCP_string join_names(const SCP_vector<SCP_string>& names);

/**
 * The arguments of one command. All functions throw LabAgentError if an argument is not correct.
 */
class LabAgentArgs {
  public:
	explicit LabAgentArgs(json_t* object) : m_object(object) {}

	bool has(const char* name) const { return json_object_get(m_object, name) != nullptr; }

	json_t* object(const char* name) const;

	SCP_string string(const char* name) const;
	SCP_string string(const char* name, const SCP_string& default_value) const { return has(name) ? string(name) : default_value; }

	bool boolean(const char* name, bool default_value) const;

	int integer(const char* name, int min, int max) const;
	int integer(const char* name, int min, int max, int default_value) const { return has(name) ? integer(name, min, max) : default_value; }

	float number(const char* name) const;
	float number(const char* name, float default_value) const { return has(name) ? number(name) : default_value; }

	vec3d vector(const char* name) const;

	// Reads a name and returns the value that belongs to it
	template <typename T>
	T choice(const char* name, const LabAgentChoices<T>& choices) const
	{
		const auto text = string(name);
		SCP_vector<SCP_string> names;
		for (const auto& [choice_name, value] : choices) {
			if (lcase_equal(choice_name, text)) {
				return value;
			}
			names.emplace_back(choice_name);
		}
		fail(name, "one of these strings: " + join_names(names));
	}
	template <typename T>
	T choice(const char* name, const LabAgentChoices<T>& choices, T default_value) const
	{
		return has(name) ? choice(name, choices) : default_value;
	}

  private:
	json_t* required(const char* name) const;
	[[noreturn]] static void fail(const char* name, const SCP_string& expected);

	json_t* m_object;
};
