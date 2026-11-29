#ifndef _WIN32

#include "headtracking/udp.h"

#include "options/Option.h"

#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
	const int DEFAULT_PORT = 4242;

	// opentrack sends exactly six doubles per frame
	const size_t PACKET_SIZE = 6 * sizeof(double);

	// Without a packet for this long the tracker is considered stopped
	const std::chrono::milliseconds ACTIVE_TIMEOUT(1000);

	// Bounds the work per frame if something floods the port; the rest is read next frame
	const int MAX_PACKETS_PER_DRAIN = 1000;

	enum PoseIndex : std::uint8_t
	{
		TX = 0, // centimeters
		TY,     // centimeters
		TZ,     // centimeters
		Yaw,    // degrees
		Pitch,  // degrees
		Roll,   // degrees
	};

	int Port = DEFAULT_PORT;

	// coverity[GLOBAL_INIT_ORDER] -- safe; OptionBuilder::finish() uses Meyers singleton
	auto PortOption __UNUSED = options::OptionBuilder<int>("Input.HeadTrackingUDPPort",
		std::pair<const char*, int>{"Head Tracking UDP Port", 1957},
		std::pair<const char*, int>{"Local port that opentrack's \"UDP over network\" output sends head tracking data to", 1958})
		.category(std::make_pair("Input", 1827))
		.level(options::ExpertLevel::Advanced)
		// A short list around opentrack's default, since the options menus can't take typed numbers
		.values({
			{4237, {"4237", -1}},
			{4238, {"4238", -1}},
			{4239, {"4239", -1}},
			{4240, {"4240", -1}},
			{4241, {"4241", -1}},
			{4242, {"4242", -1}},
			{4243, {"4243", -1}},
			{4244, {"4244", -1}},
			{4245, {"4245", -1}},
			{4246, {"4246", -1}},
			{4247, {"4247", -1}},
		})
		.default_val(DEFAULT_PORT)
		.change_listener([](int val, bool initial) {
			// Ignore hand-edited values outside the list
			Port = (val >= DEFAULT_PORT - 5 && val <= DEFAULT_PORT + 5) ? val : DEFAULT_PORT;
			if (!initial) {
				headtracking::internal::restartProvider();
			}
			return true;
		})
		.finish();

	// The wire format is little-endian; decoding byte by byte works on any host.
	double decodeLittleEndianDouble(const unsigned char* bytes)
	{
		uint64_t bits = 0;
		for (int i = 7; i >= 0; --i)
		{
			bits = (bits << 8) | bytes[i];
		}
		double value;
		static_assert(sizeof(value) == sizeof(bits), "double must be 64 bits");
		std::memcpy(&value, &bits, sizeof(value));
		return value;
	}
}

namespace headtracking::udp
{
	UDPProvider::UDPProvider()
	{
		const auto port = static_cast<unsigned short>(Port);

		mSocket = socket(AF_INET, SOCK_DGRAM, 0);
		if (mSocket < 0)
		{
			throw internal::HeadTrackingException(SCP_string("socket() failed: ") + std::strerror(errno));
		}

		const int flags = fcntl(mSocket, F_GETFL, 0);
		if (flags < 0 || fcntl(mSocket, F_SETFL, flags | O_NONBLOCK) < 0)
		{
			SCP_string err = std::strerror(errno);
			close(mSocket);
			mSocket = -1;
			throw internal::HeadTrackingException("Failed to make socket non-blocking: " + err);
		}

		sockaddr_in addr;
		std::memset(&addr, 0, sizeof(addr));
		addr.sin_family = AF_INET;
		// Loopback unless the player chose Network, so the port isn't exposed by default
		const bool network = internal::acceptNetworkSources();
		addr.sin_addr.s_addr = htonl(network ? INADDR_ANY : INADDR_LOOPBACK);
		addr.sin_port = htons(port);

		if (bind(mSocket, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
		{
			SCP_string err = std::strerror(errno);
			close(mSocket);
			mSocket = -1;
			throw internal::HeadTrackingException("Failed to bind UDP port " + std::to_string(port) + ": " + err);
		}

		mprintf(("    Listening for opentrack UDP head tracking data on %s:%u\n",
			network ? "all interfaces" : "127.0.0.1",
			static_cast<unsigned>(port)));
	}

	UDPProvider::~UDPProvider()
	{
		if (mSocket >= 0)
		{
			close(mSocket);
			mSocket = -1;
		}
	}

	void UDPProvider::drainSocket()
	{
		// Drain every queued datagram so only the newest pose is used; otherwise packets that
		// arrive faster than the frame rate would pile up in the socket buffer and add latency.
		unsigned char buffer[64];
		for (int count = 0; count < MAX_PACKETS_PER_DRAIN; ++count)
		{
			const ssize_t received = recv(mSocket, buffer, sizeof(buffer), 0);
			if (received < 0)
			{
				// EAGAIN/EWOULDBLOCK: queue is empty. Any other error: keep the last pose.
				break;
			}
			if (static_cast<size_t>(received) != PACKET_SIZE)
			{
				// Not an opentrack packet; skip it
				continue;
			}

			// The values go straight into the camera, so drop packets with NaN or infinity
			double pose[6];
			bool valid = true;
			for (int i = 0; i < 6; ++i)
			{
				pose[i] = decodeLittleEndianDouble(buffer + (i * sizeof(double)));
				valid = valid && std::isfinite(pose[i]);
			}
			if (!valid)
			{
				continue;
			}

			std::memcpy(mPose, pose, sizeof(mPose));
			mHaveData = true;
			mLastPacket = std::chrono::steady_clock::now();
		}
	}

	bool UDPProvider::isActive()
	{
		drainSocket();
		return mHaveData && (std::chrono::steady_clock::now() - mLastPacket) < ACTIVE_TIMEOUT;
	}

	bool UDPProvider::query(HeadTrackingStatus* statusOut)
	{
		drainSocket();

		if (!mHaveData)
		{
			// Nothing received yet; report a neutral pose so the view stays centered
			statusOut->x = statusOut->y = statusOut->z = 0.0f;
			statusOut->pitch = statusOut->yaw = statusOut->roll = 0.0f;
			return true;
		}

		// Same signs and scale as opentrack's FreeTrack output read by the Windows FreeTrack provider,
		// so a given opentrack profile moves the camera the same way on every platform.
		statusOut->yaw   = static_cast<float>(-mPose[Yaw] / 180.0);
		statusOut->pitch = static_cast<float>(-mPose[Pitch] / 180.0);
		statusOut->roll  = static_cast<float>(mPose[Roll] / 180.0);

		statusOut->x = static_cast<float>(mPose[TX] / 100.0);
		statusOut->y = static_cast<float>(mPose[TY] / 100.0);
		statusOut->z = static_cast<float>(mPose[TZ] / 100.0);

		return true;
	}

	SCP_string UDPProvider::getName()
	{
		return "opentrack UDP";
	}
}

#endif // !_WIN32
