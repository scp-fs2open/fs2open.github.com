#include "Random.h"
#include "RandomRange.h"

#include "math/staticrand.h"

#include <limits>
#include <random>

#include <cstdint>

#include "globalincs/pstypes.h"
#include "globalincs/systemvars.h"

namespace util {

thread_local std::mt19937 seeder {std::random_device()()};

namespace {
thread_local bool Replay_seed_initialized = false;

template <typename RngType>
class RandomImpl {
public:
	void seed(const unsigned int val)
	{
		static_assert(RngType::min() == 0, "RNG min must be 0");
		static_assert(RngType::max() == std::numeric_limits<uint32_t>::max(), "RNG max must be INT32_MAX");

		// follow srand semantics
		if (val == 1) {
			m_rng.seed();
		} else {
			m_rng.seed(val);
		}
	}

	int next()
	{
		return m_rng() & Random::MAX_VALUE;
	}

	void advance(unsigned long long distance)
	{
		m_rng.discard(distance);
	}

private:
	RngType m_rng;
};

RandomImpl<std::mt19937> SCP_rng;
} // namespace

Random::Random() = default;

void Random::seed(unsigned int val)
{
	Assert(val > 0);
	SCP_rng.seed(val);
}

void Random::seed_for_replay(unsigned int val)
{
	// Preserve the explicit seed's existing gameplay meaning; do not spend a gameplay draw
	// ordering a message or selecting asteroid split child types.
	seed(val);
	seeder.seed(val);
	Replay_seed_initialized = true;
}

bool Random::use_replay_shuffle()
{
	return Replay_seed_initialized && !(Game_mode & GM_MULTIPLAYER);
}

unsigned int Random::shuffle_seed()
{
	if (use_replay_shuffle()) {
		return static_cast<unsigned int>(seeder());
	}

	std::random_device rd;
	return rd();
}

int Random::next()
{
	return SCP_rng.next();
}

int Random::next(int modulus)
{
	Assert(modulus > 0);

	return SCP_rng.next() % modulus;
}

int Random::next(int low, int high)
{
	const int range = high - low + 1;
	Assert(range > 0);

	return low + (SCP_rng.next() % range);
}

bool Random::flip_coin()
{
	// [0, HALF_MAX_VALUE] and [HALF_MAX_VALUE+1,MAX_VALUE] are the same size
	return SCP_rng.next() <= Random::HALF_MAX_VALUE;
}

void Random::advance(unsigned long long distance)
{
	SCP_rng.advance(distance);
}

static_assert(StaticRandGenerator::max() == static_cast<unsigned int>(STATIC_RAND_MAX), "StaticRandGenerator::max() must match STATIC_RAND_MAX");

StaticRandGenerator::result_type StaticRandGenerator::operator()()
{
	// mask before the cast: static_rand() negates a negative input, which would overflow for INT_MIN
	return static_cast<result_type>(static_rand(static_cast<int>((m_seed + m_count++) & 0x7fffffffu)));
}
} // namespace util
