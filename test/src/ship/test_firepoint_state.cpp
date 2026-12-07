#include "ship/ship.h"

#include <gtest/gtest.h>

#include <iterator>

namespace
{

const FiringPattern All_patterns[] =
{
	FiringPattern::ALL_AT_ONCE,
	FiringPattern::CYCLE_FORWARD,
	FiringPattern::CYCLE_REVERSE,
	FiringPattern::RANDOM_EXHAUSTIVE,
	FiringPattern::RANDOM_NONREPEATING,
	FiringPattern::RANDOM_REPEATING,
};

} // namespace

// the HUD, check_los and the secondary reload all rely on peek() predicting the next volley
TEST(FirepointStateTest, peek_matches_following_next)
{
	const int num_points = 5;
	const int shot_counts[] = { 1, 2, 3, 5, 2, 4, 1, 3 };

	for (auto pattern : All_patterns)
	{
		FirepointState state;
		state.seed(12345);
		state.reset(num_points);

		for (int volley = 0; volley < 40; volley++)
		{
			int shot_count = shot_counts[volley % std::size(shot_counts)];

			SCP_vector<int> peeked;
			for (int shot = 0; shot < shot_count; shot++)
				peeked.push_back(state.peek(pattern, shot, num_points));

			for (int shot = 0; shot < shot_count; shot++)
				EXPECT_EQ(peeked[shot], state.next(pattern, shot, num_points)) << "pattern " << static_cast<int>(pattern) << ", volley " << volley << ", shot " << shot;

			state.post_fire(pattern, shot_count, num_points);
		}
	}
}
