
#include "headtracking/headtracking.h"
#include "headtracking/headtracking_internal.h"

#ifdef WIN32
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

#ifdef WIN32
		// The Windows providers have no network setting
		const int MaxMode = ModeLocal;
#else
		const int MaxMode = ModeNetwork;
#endif

		// The player's option, and whether the game asked for head tracking at all (not on a standalone server)
		int mode = ModeLocal;
		bool initRequested = false;

		bool startProvider()
		{
			mprintf(("Initializing head tracking...\n"));

#ifdef WIN32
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
		auto HeadTrackingOption __UNUSED = options::OptionBuilder<int>("Input.HeadTracking",
			std::pair<const char*, int>{"Head Tracking", 1955},
#ifdef WIN32
			std::pair<const char*, int>{"Use a head tracker (TrackIR or FreeTrack) to move the cockpit view", 1956})
			.values({
				{ModeOff, {"Off", 1286}},
				{ModeLocal, {"On", 1285}},
			})
			// An int option, so it must not become a checkbox that saves true/false
			.flags({options::OptionFlags::ForceMultiValueSelection})
#else
			std::pair<const char*, int>{"Use opentrack UDP head tracking to move the cockpit view. Network also accepts trackers on other devices, such as a phone.", 1956})
			.values({
				{ModeOff, {"Off", 1286}},
				{ModeLocal, {"This Computer Only", 1959}},
				{ModeNetwork, {"Network", 1960}},
			})
#endif
			.category(std::make_pair("Input", 1827))
			.level(options::ExpertLevel::Beginner)
			.default_val(ModeLocal)
			.change_listener([](int val, bool) {
				const int oldMode = mode;
				mode = (val >= ModeOff && val <= MaxMode) ? val : ModeLocal;
				if (!initRequested || mode == oldMode) {
					// Before init(), which checks the option itself
					return true;
				}
				if (mode == ModeOff) {
					mprintf(("Head tracking disabled by option\n"));
					currentProvider.reset();
				} else {
					// Start, or restart so a network provider picks up the new address
					currentProvider.reset();
					startProvider();
				}
				return true;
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
