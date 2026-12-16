#include "utils/Random.h"

#include <gtest/gtest.h>

#include <vector>

namespace
{

// returns 4, 11, 18, ... so the expected permutation doesn't depend on any RNG state; the nonzero
// min() checks that the shuffle subtracts it
class CountingGenerator
{
	unsigned int m_count = 0;
public:
	using result_type = unsigned int;

	static constexpr result_type min() { return 1; }
	static constexpr result_type max() { return 0x3fffffff; }

	result_type operator()() { return min() + 7 * m_count++ + 3; }
};

} // namespace

// multiplayer relies on every compiler producing this exact permutation
TEST(DeterministicShuffleTest, golden_permutation)
{
	std::vector<int> values = { 0, 1, 2, 3, 4, 5 };
	util::deterministic_shuffle(values.begin(), values.end(), CountingGenerator());

	const std::vector<int> expected = { 2, 5, 4, 1, 0, 3 };
	EXPECT_EQ(expected, values);
}
