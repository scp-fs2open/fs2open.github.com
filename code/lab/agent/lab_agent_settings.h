#pragma once

#include "lab/agent/lab_agent_json.h"

#include <functional>

class LabManager;

/**
 * One value that a client can read and change
 */
struct LabAgentSetting {
	enum class Type { Bool, Int, Float, Enum };

	SCP_string name;
	SCP_string description;
	Type type = Type::Bool;

	// Limits for Int and Float
	double min = 0.0;
	double max = 0.0;

	// Values for Enum. The set and get functions use the index into this list.
	SCP_vector<SCP_string> values;

	std::function<double()> get;
	std::function<void(double)> set;

	// Empty if the setting is always available
	std::function<bool()> available;

	// The value for reset(). The constructor of LabAgentSettings uses the current value if this is empty.
	std::function<double()> get_default;
	// False if a different setting or the background owns the value
	bool can_reset = true;

	LabAgentSetting& availableIf(std::function<bool()> condition);
	LabAgentSetting& resetWith(std::function<double()> default_value);
	LabAgentSetting& noReset();

	bool isAvailable() const { return !available || available(); }

	// Returns the value as JSON
	json_ptr toJson() const;

	// Changes a JSON value to a number for the set function. Throws LabAgentError if the value is not correct.
	double fromJson(const json_t* value) const;
};

/**
 * The list of all lab settings. The help text, the checks and the state report use this list.
 */
class LabAgentSettings {
  public:
	explicit LabAgentSettings(LabManager& lab);

	// The name, the type, the limits and the current value of each setting
	json_ptr describe() const;

	// The current value of each available setting
	json_ptr values() const;

	// Changes the settings in a JSON object. If one value is not correct, it changes nothing and throws LabAgentError.
	void apply(json_t* changes) const;

	// Sets the settings to the values that they have directly after the current object and background load
	void reset() const;

  private:
	void addRenderFlags(LabManager& lab);
	void addLightSettings(LabManager& lab);
	void addShadowSettings();
	void addSsaoSettings();
	void addVolumetricSettings();

	LabAgentSetting& addBool(const char* name, const char* description, std::function<bool()> get, std::function<void(bool)> set);
	LabAgentSetting& addInt(const char* name, const char* description, int min, int max, std::function<int()> get, std::function<void(int)> set);
	LabAgentSetting& addFloat(const char* name, const char* description, float min, float max, std::function<float()> get, std::function<void(float)> set);
	LabAgentSetting& addEnum(const char* name, const char* description, SCP_vector<SCP_string> values, std::function<int()> get, std::function<void(int)> set);

	SCP_vector<LabAgentSetting> m_settings;
};
