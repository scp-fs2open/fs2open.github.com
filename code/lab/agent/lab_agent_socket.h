#pragma once

#include "globalincs/pstypes.h"
#include "network/psnet2.h"

/**
 * A TCP server that sends and receives lines of text. It accepts connections only from this computer.
 *
 * No function of this class blocks. All functions must be called from the main thread.
 */
class LabAgentSocket {
  public:
	struct Line {
		int client;
		SCP_string text;
	};

	explicit LabAgentSocket(uint16_t port);
	~LabAgentSocket();

	LabAgentSocket(const LabAgentSocket&) = delete;
	LabAgentSocket& operator=(const LabAgentSocket&) = delete;

	// Accepts new clients, sends the waiting output and returns the complete lines that arrived
	SCP_vector<Line> poll();

	// Sends the reply for one line to a client. Send one reply for each line. Does nothing if the client is not connected any more.
	void send(int client, const SCP_string& text);

	// Closes the connection to a client. Waiting output is lost.
	void disconnect(int client);

  private:
	struct Client {
		int id;
		SOCKET socket;
		SCP_string input;
		SCP_string output;
		// The lines from this client that have no reply yet
		int open_lines = 0;
		// The client closed its side. Close this side after all replies are sent.
		bool input_closed = false;
		bool failed = false;
	};

	void acceptClients();
	static void readInput(Client& client);
	static void writeOutput(Client& client);
	void removeClosedClients();

	SOCKET m_listener = INVALID_SOCKET;
	SCP_vector<Client> m_clients;
	int m_next_id = 1;
#ifdef _WIN32
	bool m_winsock_started = false;
#endif
};
