
#include "headtracking/headtracking.h"
#include "headtracking/headtracking_internal.h"

#ifdef _WIN32
#include "headtracking/trackir.h"
#include "headtracking/freetrack.h"
#else
#include "headtracking/udp.h"
#endif

#include "options/Option.h"

#include <memory>

namespace headtracking
{
	std::unique_ptr<internal::HeadTrackingProvider> currentProvider = nullptr;
	HeadTrackingStatus status;

	template<class Provider>
	std::unique_ptr<internal::HeadTrackingProvider> initProvider()
	{
		std::unique_ptr<internal::HeadTrackingProvider> provider;
		try
		{
			provider.reset(new Provider());
			mprintf(("    Successfully initialized '%s'\n", Provider::getName().c_str() ));

			return provider;
		}
		catch(const internal::HeadTrackingException& e)
		{
			mprintf(("    Failed to initialize '%s': %s.\n", Provider::getName().c_str(), e.what() ));

			return nullptr;
		}
	}

	namespace
	{
		// Values of the Input.HeadTracking option
		const int ModeOff = 0;
		const int ModeLocal = 1;   // On; network providers only accept data from this computer
		const int ModeNetwork = 2; // On; network providers also accept data from other devices

#ifdef _WIN32
		// The Windows providers have no network setting
		const int MaxMode = ModeLocal;
#else
		const int MaxMode = ModeNetwork;
#endif

		// The player's option, and whether the game asked for head tracking at all (not on a standalone server)
		int mode = ModeLocal;
		bool initRequested = false;

		int validMode(int val)
		{
			return (val >= ModeOff && val <= MaxMode) ? val : ModeLocal;
		}

		bool startProvider()
		{
			mprintf(("Initializing head tracking...\n"));

#ifdef _WIN32
			auto tir = initProvider<trackir::TrackIRProvider>();
			if (tir)
			{
				currentProvider = std::move(tir);
				return true;
			}

			auto freetrack = initProvider<freetrack::FreeTrackProvider>();
			if (freetrack)
			{
				currentProvider = std::move(freetrack);
				return true;
			}
#else
			auto udpProvider = initProvider<udp::UDPProvider>();
			if (udpProvider)
			{
				currentProvider = std::move(udpProvider);
				return true;
			}
#endif

			mprintf(("  No supported provider found, headtracking will be disabled...\n"));
			return false;
		}

		// coverity[GLOBAL_INIT_ORDER] -- safe; OptionBuilder::finish() uses Meyers singleton
		const auto HeadTrackingOption = options::OptionBuilder<int>("Input.HeadTracking",
			std::pair<const char*, int>{"Head Tracking", 1955},
#ifdef _WIN32
			std::pair<const char*, int>{"Use a head tracker (TrackIR or FreeTrack) to move the cockpit view", 1956})
			.values({
				{ModeOff, {"Off", 1286}},
				{ModeLocal, {"On", 1285}},
			})
			// An int option, so it must not become a checkbox that saves true/false
			.flags({options::OptionFlags::ForceMultiValueSelection})
#else
			std::pair<const char*, int>{"Use opentrack UDP head tracking to move the cockpit view. Network also accepts trackers on other devices, such as a phone.", 1957})
			.values({
				{ModeOff, {"Off", 1286}},
				{ModeLocal, {"This Computer Only", 1958}},
				{ModeNetwork, {"Network", 1959}},
			})
#endif
			.category(std::make_pair("Input", 1827))
			.level(options::ExpertLevel::Beginner)
			// Just above the port option, so the two stay together
			.importance(51)
			.default_val(ModeLocal)
			.change_listener([](int val, bool initial) {
				if (initial || !initRequested) {
					// init() reads the saved value itself, so it also works with in-game options disabled
					return true;
				}
#ifdef _WIN32
				// Re-creating the TrackIR provider mid-session would reload its DLL without unregistering,
				// so the change takes effect after a restart
				SCP_UNUSED(val);
				return false;
#else
				const int newMode = validMode(val);
				if (newMode == mode) {
					return true;
				}
				mode = newMode;
				if (mode == ModeOff) {
					mprintf(("Head tracking disabled by option\n"));
					currentProvider.reset();
				} else {
					// Start, or restart so a network provider picks up the new address
					internal::restartProvider();
				}
				return true;
#endif
			})
			.finish();
	}

	void internal::restartProvider()
	{
		if (!initRequested || mode == ModeOff)
		{
			return;
		}

		// Release the old provider first so a listener can rebind its port
		currentProvider.reset();
		startProvider();
	}

	bool internal::acceptNetworkSources()
	{
		return mode == ModeNetwork;
	}

	bool init()
	{
		initRequested = true;

		// Read the saved setting here rather than relying on the change listener, which only
		// runs at startup when in-game options are enabled
		mode = validMode(HeadTrackingOption->getValue());

		if (mode == ModeOff)
		{
			mprintf(("Head tracking is turned off in the options\n"));
			return false;
		}

		return startProvider();
	}

	bool isEnabled()
	{
		return currentProvider != nullptr && currentProvider->isActive();
	}

	bool query()
	{
		if (currentProvider == nullptr)
		{
			return false;
		}

		return currentProvider->query(&status);
	}

	HeadTrackingStatus* getStatus()
	{
		return &status;
	}

	void shutdown()
	{
		initRequested = false;
		currentProvider.reset();
	}
}
