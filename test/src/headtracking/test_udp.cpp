#ifndef _WIN32

#include <gtest/gtest.h>

#include "headtracking/udp.h"

#include <arpa/inet.h>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

using headtracking::HeadTrackingStatus;
using headtracking::udp::UDPProvider;

namespace {

// Sends opentrack-format packets to a provider listening on the loopback interface
class Sender {
  public:
	explicit Sender(unsigned short port)
	{
		_socket = socket(AF_INET, SOCK_DGRAM, 0);
		std::memset(&_addr, 0, sizeof(_addr));
		_addr.sin_family = AF_INET;
		_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		_addr.sin_port = htons(port);
	}
	~Sender() { close(_socket); }
	Sender(const Sender&) = delete;
	Sender& operator=(const Sender&) = delete;

	void sendBytes(const std::vector<unsigned char>& bytes)
	{
		sendto(_socket, bytes.data(), bytes.size(), 0, reinterpret_cast<const sockaddr*>(&_addr), sizeof(_addr));
	}

	// x, y, z in centimeters; yaw, pitch, roll in degrees
	void sendPose(double x, double y, double z, double yaw, double pitch, double roll)
	{
		const double values[6] = {x, y, z, yaw, pitch, roll};
		std::vector<unsigned char> bytes;
		for (double value : values) {
			std::uint64_t bits;
			std::memcpy(&bits, &value, sizeof(bits));
			for (int i = 0; i < 8; ++i) {
				bytes.push_back(static_cast<unsigned char>(bits >> (8 * i))); // little-endian
			}
		}
		sendBytes(bytes);
	}

  private:
	int _socket = -1;
	sockaddr_in _addr{};
};

// Loopback delivery is normally immediate, but give the kernel a moment
bool waitForActive(UDPProvider& provider)
{
	for (int i = 0; i < 100; ++i) {
		if (provider.isActive()) {
			return true;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return false;
}

void settle()
{
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
}

} // namespace

TEST(HeadTrackingUDP, inactiveWithoutPackets)
{
	UDPProvider provider(0, false);
	ASSERT_NE(provider.boundPort(), 0);
	EXPECT_FALSE(provider.isActive());

	// A neutral pose until the first packet
	HeadTrackingStatus status;
	status.yaw = status.pitch = status.roll = status.x = status.y = status.z = 1.0f;
	ASSERT_TRUE(provider.query(&status));
	EXPECT_EQ(status.yaw, 0.0f);
	EXPECT_EQ(status.x, 0.0f);
}

TEST(HeadTrackingUDP, convertsUnitsAndSigns)
{
	UDPProvider provider(0, false);
	Sender sender(provider.boundPort());

	sender.sendPose(10.0, -20.0, 30.0, 90.0, -45.0, 18.0);
	ASSERT_TRUE(waitForActive(provider));

	HeadTrackingStatus status;
	ASSERT_TRUE(provider.query(&status));
	EXPECT_FLOAT_EQ(status.x, 0.1f);
	EXPECT_FLOAT_EQ(status.y, -0.2f);
	EXPECT_FLOAT_EQ(status.z, 0.3f);
	EXPECT_FLOAT_EQ(status.yaw, -0.5f);
	EXPECT_FLOAT_EQ(status.pitch, 0.25f);
	EXPECT_FLOAT_EQ(status.roll, 0.1f);
}

TEST(HeadTrackingUDP, newestPacketWins)
{
	UDPProvider provider(0, false);
	Sender sender(provider.boundPort());

	for (int i = 1; i <= 50; ++i) {
		sender.sendPose(0.0, 0.0, 0.0, static_cast<double>(i), 0.0, 0.0);
	}
	settle();

	HeadTrackingStatus status;
	ASSERT_TRUE(provider.isActive());
	ASSERT_TRUE(provider.query(&status));
	EXPECT_FLOAT_EQ(status.yaw, -50.0f / 180.0f);
}

TEST(HeadTrackingUDP, ignoresWrongSize)
{
	UDPProvider provider(0, false);
	Sender sender(provider.boundPort());

	sender.sendBytes(std::vector<unsigned char>(47, 0));
	sender.sendBytes(std::vector<unsigned char>(49, 0));
	settle();

	EXPECT_FALSE(provider.isActive());
}

TEST(HeadTrackingUDP, ignoresInvalidValues)
{
	UDPProvider provider(0, false);
	Sender sender(provider.boundPort());

	sender.sendPose(0.0, 0.0, 0.0, 36.0, 0.0, 0.0);
	ASSERT_TRUE(waitForActive(provider));

	const double nan = std::numeric_limits<double>::quiet_NaN();
	const double inf = std::numeric_limits<double>::infinity();
	sender.sendPose(nan, 0.0, 0.0, 0.0, 0.0, 0.0);
	sender.sendPose(0.0, 0.0, 0.0, inf, 0.0, 0.0);
	sender.sendPose(0.0, 1e300, 0.0, 0.0, 0.0, 0.0); // finite, but overflows a float
	sender.sendPose(1000.5, 0.0, 0.0, 0.0, 0.0, 0.0);
	sender.sendPose(0.0, 0.0, 0.0, 0.0, 0.0, -360.5);
	settle();

	// The last valid pose is kept
	HeadTrackingStatus status;
	ASSERT_TRUE(provider.query(&status));
	EXPECT_FLOAT_EQ(status.yaw, -0.2f);
	EXPECT_FLOAT_EQ(status.x, 0.0f);
	EXPECT_FLOAT_EQ(status.y, 0.0f);
	EXPECT_FLOAT_EQ(status.roll, 0.0f);

	// The limits themselves are accepted
	sender.sendPose(-1000.0, 0.0, 0.0, 360.0, 0.0, 0.0);
	settle();
	ASSERT_TRUE(provider.query(&status));
	EXPECT_FLOAT_EQ(status.x, -10.0f);
	EXPECT_FLOAT_EQ(status.yaw, -2.0f);
}

TEST(HeadTrackingUDP, dropsStaleBacklogWithoutGoingInactive)
{
	UDPProvider provider(0, false);
	Sender sender(provider.boundPort());

	sender.sendPose(0.0, 0.0, 0.0, 10.0, 0.0, 0.0);
	ASSERT_TRUE(waitForActive(provider));

	// Nobody reads the socket for longer than the timeout, as in a menu, while packets queue up
	std::this_thread::sleep_for(std::chrono::milliseconds(1100));
	sender.sendPose(0.0, 0.0, 0.0, 20.0, 0.0, 0.0);
	settle();

	// The backlog is discarded, but the unread time doesn't count as the tracker stopping,
	// so the provider stays active with the pose from before the gap
	EXPECT_TRUE(provider.isActive());
	HeadTrackingStatus status;
	ASSERT_TRUE(provider.query(&status));
	EXPECT_FLOAT_EQ(status.yaw, -10.0f / 180.0f);

	// Packets that keep arriving are used again
	sender.sendPose(0.0, 0.0, 0.0, 30.0, 0.0, 0.0);
	settle();
	ASSERT_TRUE(provider.query(&status));
	EXPECT_FLOAT_EQ(status.yaw, -30.0f / 180.0f);
}

TEST(HeadTrackingUDP, goesInactiveWhenPacketsStop)
{
	UDPProvider provider(0, false);
	Sender sender(provider.boundPort());

	sender.sendPose(0.0, 0.0, 0.0, 10.0, 0.0, 0.0);
	ASSERT_TRUE(waitForActive(provider));

	// Keep polling, as the game does every frame, with no new packets
	const auto start = std::chrono::steady_clock::now();
	while (provider.isActive()) {
		ASSERT_LT(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(2000));
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(900));
}

TEST(HeadTrackingUDP, failsWhenPortIsTaken)
{
	UDPProvider first(0, false);
	EXPECT_THROW(UDPProvider(first.boundPort(), false), headtracking::internal::HeadTrackingException);
}

#endif // !_WIN32
