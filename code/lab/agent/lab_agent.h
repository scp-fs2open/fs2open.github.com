#pragma once

#include "globalincs/pstypes.h"
#include "libs/jansson.h"

#include <memory>

class LabManager;

/**
 * Lets a program control the lab through a local TCP port.
 *
 * Each request and each reply is one line of JSON:
 *   {"id": 1, "command": "load", "args": {"type": "ship", "name": "GTF Ulysses"}}
 *   {"id": 1, "ok": true, "result": {...}}
 *   {"id": 1, "ok": false, "error": "..."}
 *
 * The lab executes the requests one at a time, in the sequence of their arrival. The command "help" describes all commands.
 * scripts/lab_agent.py is a client for the command line and an MCP server for agents.
 */
class LabAgent {
  public:
	explicit LabAgent(uint16_t port);
	~LabAgent();

	// Executes the waiting requests. Call this before the lab renders a frame.
	void onFrame(LabManager& lab);

  private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
