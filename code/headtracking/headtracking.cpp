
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
		// The player's option, and whether the game asked for head tracking at all (not on a standalone server)
		bool optionEnabled = true;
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
		auto HeadTrackingOption __UNUSED = options::OptionBuilder<bool>("Input.HeadTracking",
			std::pair<const char*, int>{"Head Tracking", 1955},
			std::pair<const char*, int>{"Use a head tracker (TrackIR, FreeTrack, or opentrack UDP) to move the cockpit view", 1956})
			.category(std::make_pair("Input", 1827))
			.level(options::ExpertLevel::Beginner)
			.default_val(true)
			.change_listener([](bool val, bool) {
				optionEnabled = val;
				if (!initRequested) {
					// init() has not run yet; it will check the option itself
					return true;
				}
				if (!val) {
					mprintf(("Head tracking disabled by option\n"));
					currentProvider.reset();
				} else if (currentProvider == nullptr) {
					startProvider();
				}
				return true;
			})
			.finish();
	}

	void internal::restartProvider()
	{
		if (!initRequested || !optionEnabled)
		{
			return;
		}

		// Release the old provider first so a listener can rebind its port
		currentProvider.reset();
		startProvider();
	}

	bool init()
	{
		initRequested = true;

		if (!optionEnabled)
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
