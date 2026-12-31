#pragma once

#include "lab/agent/lab_agent_json.h"
#include "lab/agent/lab_agent_tasks.h"

class LabAgentSettings;
class LabManager;

// The data that a command can use
struct LabAgentContext {
	LabManager& lab;
	const LabAgentSettings& settings;
};

struct LabAgentCommand {
	struct Argument {
		const char* name;
		const char* description;
	};

	const char* name;
	const char* description;
	SCP_vector<Argument> arguments;
	LabAgentResult (*execute)(const LabAgentContext& context, const LabAgentArgs& args);
};

// The list of all commands. The command "help" and the argument check use it.
const SCP_vector<LabAgentCommand>& lab_agent_commands();
