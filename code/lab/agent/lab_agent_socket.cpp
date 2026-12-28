#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "lab/agent/lab_agent_socket.h"

namespace {
// A command is a short line. A client that sends more than this is not a lab client.
constexpr size_t MAX_LINE_LENGTH = 1024 * 1024;

#ifdef MSG_NOSIGNAL
constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
constexpr int SEND_FLAGS = 0;
#endif

bool last_call_would_block()
{
	const int error = WSAGetLastError();
#ifdef _WIN32
	return error == WSAEWOULDBLOCK;
#else
	return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
#endif
}

bool set_non_blocking(SOCKET socket)
{
	unsigned long enable = 1;
	return ioctlsocket(socket, FIONBIO, &enable) != SOCKET_ERROR;
}
} // namespace

LabAgentSocket::LabAgentSocket(uint16_t port)
{
#ifdef _WIN32
	// Winsock counts the calls, so this is correct also when psnet started it before
	WSADATA wsa_data;
	if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
		mprintf(("Lab agent: Winsock did not start.\n"));
		return;
	}
	m_winsock_started = true;
#endif

	m_listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (m_listener == INVALID_SOCKET) {
		mprintf(("Lab agent: Cannot create a socket, error %d.\n", WSAGetLastError()));
		return;
	}

#ifndef _WIN32
	// Lets the lab open the port again immediately. On Windows, this option lets two programs use the same port.
	int reuse = 1;
	setsockopt(m_listener, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
#endif

	sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_port = htons(port);
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

	if (::bind(m_listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR ||
		::listen(m_listener, 4) == SOCKET_ERROR || !set_non_blocking(m_listener)) {
		mprintf(("Lab agent: Cannot listen on port %d, error %d.\n", static_cast<int>(port), WSAGetLastError()));
		closesocket(m_listener);
		m_listener = INVALID_SOCKET;
		return;
	}

	mprintf(("Lab agent: Listening on 127.0.0.1:%d.\n", static_cast<int>(port)));
}

LabAgentSocket::~LabAgentSocket()
{
	for (auto& client : m_clients) {
		writeOutput(client);
		closesocket(client.socket);
	}

	if (m_listener != INVALID_SOCKET) {
		closesocket(m_listener);
	}

#ifdef _WIN32
	if (m_winsock_started) {
		WSACleanup();
	}
#endif
}

SCP_vector<LabAgentSocket::Line> LabAgentSocket::poll()
{
	acceptClients();

	SCP_vector<Line> lines;
	for (auto& client : m_clients) {
		writeOutput(client);
		readInput(client);

		size_t start = 0;
		for (auto end = client.input.find('\n'); end != SCP_string::npos; end = client.input.find('\n', start)) {
			lines.push_back({client.id, client.input.substr(start, end - start)});
			++client.open_lines;
			start = end + 1;
		}
		client.input.erase(0, start);

		if (client.input.size() > MAX_LINE_LENGTH) {
			client.failed = true;
		}
	}

	removeClosedClients();
	return lines;
}

void LabAgentSocket::send(int client, const SCP_string& text)
{
	for (auto& entry : m_clients) {
		if (entry.id == client) {
			entry.output += text;
			entry.output += '\n';
			--entry.open_lines;
			writeOutput(entry);
			return;
		}
	}
}

void LabAgentSocket::disconnect(int client)
{
	for (auto& entry : m_clients) {
		if (entry.id == client) {
			entry.failed = true;
		}
	}
	removeClosedClients();
}

void LabAgentSocket::acceptClients()
{
	if (m_listener == INVALID_SOCKET) {
		return;
	}

	while (true) {
		const SOCKET socket = ::accept(m_listener, nullptr, nullptr);
		if (socket == INVALID_SOCKET) {
			return;
		}

		// The accepted socket does not get the non-blocking mode of the listener on all systems
		if (!set_non_blocking(socket)) {
			closesocket(socket);
			continue;
		}

#ifdef SO_NOSIGPIPE
		int no_signal = 1;
		setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &no_signal, sizeof(no_signal));
#endif

		Client client;
		client.id = m_next_id++;
		client.socket = socket;
		m_clients.push_back(std::move(client));
	}
}

void LabAgentSocket::readInput(Client& client)
{
	char buffer[4096];

	while (!client.failed && !client.input_closed && client.input.size() <= MAX_LINE_LENGTH) {
		const auto received = ::recv(client.socket, buffer, sizeof(buffer), 0);
		if (received > 0) {
			client.input.append(buffer, static_cast<size_t>(received));
		} else if (received == 0) {
			client.input_closed = true;
		} else {
			client.failed = !last_call_would_block();
			return;
		}
	}
}

void LabAgentSocket::writeOutput(Client& client)
{
	while (!client.failed && !client.output.empty()) {
		const auto length = static_cast<int>(std::min(client.output.size(), static_cast<size_t>(64 * 1024)));
		const auto sent = ::send(client.socket, client.output.data(), length, SEND_FLAGS);
		if (sent <= 0) {
			client.failed = !last_call_would_block();
			return;
		}
		client.output.erase(0, static_cast<size_t>(sent));
	}
}

void LabAgentSocket::removeClosedClients()
{
	const auto is_closed = [](const Client& client) {
		return client.failed || (client.input_closed && client.open_lines <= 0 && client.output.empty());
	};

	for (const auto& client : m_clients) {
		if (is_closed(client)) {
			closesocket(client.socket);
		}
	}
	m_clients.erase(std::remove_if(m_clients.begin(), m_clients.end(), is_closed), m_clients.end());
}
