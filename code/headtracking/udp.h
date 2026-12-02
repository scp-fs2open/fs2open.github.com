#ifndef HEADTRACKING_UDP_H
#define HEADTRACKING_UDP_H

#ifndef _WIN32

#include "headtracking/headtracking.h"
#include "headtracking/headtracking_internal.h"

#include <chrono>

namespace headtracking::udp
{
	/**
	 * @brief Receives head pose from opentrack's "UDP over network" output
	 * (also used by Eyeware Beam and other opentrack-compatible senders).
	 *
	 * Each datagram is 48 bytes: six little-endian IEEE 754 doubles
	 * { X, Y, Z (centimeters), Yaw, Pitch, Roll (degrees) }.
	 *
	 * Listens on port 4242 by default, set by the Input.HeadTrackingUDPPort option. Only
	 * this computer can send to it unless Input.HeadTracking is set to Network.
	 *
	 * The provider only reports itself active while packets are arriving, so having the
	 * listener open with no tracker running does not disable the regular view controls.
	 */
	class UDPProvider : public internal::HeadTrackingProvider
	{
	private:
		int mSocket = -1;
		bool mHaveData = false;
		double mPose[6] = {};
		std::chrono::steady_clock::time_point mLastPacket;
		std::chrono::steady_clock::time_point mLastDrain;
		bool mDiscardBacklog = false; // until the queue has been emptied once

		// Reads all queued datagrams, keeping only the newest pose
		void drainSocket();

	public:
		// Uses the port and network setting from the options
		UDPProvider();

		// Port 0 picks a free port; see boundPort()
		UDPProvider(unsigned short port, bool network);

		~UDPProvider() override;

		UDPProvider(const UDPProvider&) = delete;
		UDPProvider& operator=(const UDPProvider&) = delete;

		bool query(HeadTrackingStatus* statusOut) override;

		// True only while opentrack is sending; lets normal view slewing work otherwise
		bool isActive() override;

		// The local port the socket is bound to
		unsigned short boundPort() const;

		static SCP_string getName();
	};
}

#endif // !_WIN32

#endif // HEADTRACKING_UDP_H
