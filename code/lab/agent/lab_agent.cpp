#include "lab/agent/lab_agent.h"

#include "lab/agent/lab_agent_commands.h"
#include "lab/agent/lab_agent_settings.h"
#include "lab/agent/lab_agent_socket.h"

#include <optional>

struct LabAgent::Impl {
	struct PendingTask {
		int client;
		json_ptr id;
		std::unique_ptr<LabAgentTask> task;
	};

	explicit Impl(uint16_t port) : socket(port) {}

	LabAgentSocket socket;
	SCP_deque<LabAgentSocket::Line> requests;
	std::optional<PendingTask> pending;
	std::unique_ptr<LabAgentSettings> settings;

	void executeRequest(LabManager& lab, const LabAgentSocket::Line& request);
	void updatePending();
	void reply(int client, const json_ptr& id, json_ptr result);
	void replyError(int client, const json_ptr& id, const SCP_string& message);
};

namespace {
LabAgentResult execute_command(const LabAgentContext& context, const json_t* message)
{
	const char* name = json_string_value(json_object_get(message, "command"));
	if (name == nullptr) {
		throw LabAgentError("The request needs the string 'command'.");
	}

	const auto& commands = lab_agent_commands();
	const auto command = std::find_if(commands.begin(), commands.end(), [name](const LabAgentCommand& entry) { return !strcmp(entry.name, name); });
	if (command == commands.end()) {
		throw LabAgentError("The command '" + SCP_string(name) + "' does not exist. Use the command 'help'.");
	}

	const json_ptr no_arguments(json_object());
	json_t* arguments = json_object_get(message, "args");
	if (arguments == nullptr) {
		arguments = no_arguments.get();
	}
	if (!json_is_object(arguments)) {
		throw LabAgentError("'args' must be an object.");
	}
	for (const auto& [argument, value] : json::object_range(arguments)) {
		SCP_UNUSED(value);
		const SCP_string argument_name = argument;
		if (std::none_of(command->arguments.begin(), command->arguments.end(),
				[&argument_name](const LabAgentCommand::Argument& entry) { return argument_name == entry.name; })) {
			throw LabAgentError("The command '" + SCP_string(name) + "' has no argument '" + argument_name + "'. Use the command 'help'.");
		}
	}

	return command->execute(context, LabAgentArgs(arguments));
}
} // namespace

LabAgent::LabAgent(uint16_t port) : m_impl(new Impl(port)) {}

LabAgent::~LabAgent() = default;

void LabAgent::onFrame(LabManager& lab)
{
	auto& impl = *m_impl;

	if (impl.settings == nullptr) {
		impl.settings = std::make_unique<LabAgentSettings>(lab);
	}

	for (auto& line : impl.socket.poll()) {
		impl.requests.push_back(std::move(line));
	}

	if (impl.pending) {
		impl.updatePending();
	}

	while (!impl.pending && !impl.requests.empty()) {
		const auto request = std::move(impl.requests.front());
		impl.requests.pop_front();
		impl.executeRequest(lab, request);
	}
}

void LabAgent::Impl::reply(int client, const json_ptr& id, json_ptr result)
{
	const json_ptr message(json_object());
	json_object_set(message.get(), "id", id.get());
	set_bool(message.get(), "ok", true);
	set_json(message.get(), "result", std::move(result));
	socket.send(client, json_dump_string(message.get(), JSON_COMPACT | JSON_REAL_PRECISION(6)));
}

void LabAgent::Impl::replyError(int client, const json_ptr& id, const SCP_string& message)
{
	const json_ptr reply(json_object());
	json_object_set(reply.get(), "id", id.get());
	set_bool(reply.get(), "ok", false);
	set_string(reply.get(), "error", message);
	socket.send(client, json_dump_string(reply.get(), JSON_COMPACT));
}

void LabAgent::Impl::executeRequest(LabManager& lab, const LabAgentSocket::Line& request)
{
	json_error_t error;
	const json_ptr message(json_loadb(request.text.data(), request.text.size(), 0, &error));
	if (message == nullptr || !json_is_object(message.get())) {
		// This is not a lab client. A web page could send an HTTP request with commands in its body, so stop here.
		mprintf(("Lab agent: Closed a connection because of a line that is not a JSON object.\n"));
		socket.disconnect(request.client);
		requests.erase(std::remove_if(requests.begin(), requests.end(),
						   [&request](const LabAgentSocket::Line& other) { return other.client == request.client; }),
			requests.end());
		return;
	}

	mprintf(("Lab agent: %s\n", request.text.c_str()));

	// A request without an ID gets a reply with the ID null
	json_t* request_id = json_object_get(message.get(), "id");
	json_ptr id(request_id != nullptr ? json_incref(request_id) : json_null());

	try {
		auto result = execute_command({lab, *settings}, message.get());
		if (auto* task = std::get_if<std::unique_ptr<LabAgentTask>>(&result)) {
			pending = PendingTask{request.client, std::move(id), std::move(*task)};
		} else {
			reply(request.client, id, std::move(std::get<json_ptr>(result)));
		}
	} catch (const std::exception& e) {
		replyError(request.client, id, e.what());
	}
}

void LabAgent::Impl::updatePending()
{
	try {
		auto result = pending->task->update();
		if (result == nullptr) {
			return;
		}
		reply(pending->client, pending->id, std::move(result));
	} catch (const std::exception& e) {
		replyError(pending->client, pending->id, e.what());
	}
	pending.reset();
}
