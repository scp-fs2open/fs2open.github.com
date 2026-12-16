
#include <gtest/gtest.h>

#include <parse/sexp/SexpHelpIndex.h>
#include <parse/sexp.h>

#include <algorithm>

using sexp::SexpHelpSearchResult;

namespace {

bool containsOperator(const SCP_vector<SexpHelpSearchResult>& results, const char* opName)
{
	return std::any_of(results.begin(), results.end(), [opName](const SexpHelpSearchResult& r) {
		return static_cast<size_t>(r.op_index) < Operators.size() && Operators[r.op_index].text == opName;
	});
}

} // namespace

TEST(SexpHelpIndex, SingleWordNameMatchFindsOperator)
{
	sexp::SexpHelpIndex index;
	index.build();

	// "disable" is distinctive enough (~10 operators) to land well inside the default result
	// cap. A single very generic word like "turret" matches 30+ operators and is already fully
	// handled, uncapped, by the quick-search popup's own plain name-substring pass -- this index
	// only needs to additionally surface it within its default result count for queries specific
	// enough to be worth ranking at all.
	const auto results = index.query("disable");
	EXPECT_TRUE(containsOperator(results, "turret-subsys-target-disable"));
}

TEST(SexpHelpIndex, VeryBroadSingleWordQueryIsRankedNotLost)
{
	sexp::SexpHelpIndex index;
	index.build();

	// A single very common word (30+ matching operators) won't fit the default cap, but the
	// operator must still be *somewhere* in a sufficiently large result set, not dropped or
	// scored incorrectly.
	const auto results = index.query("turret", /*max_results=*/100);
	EXPECT_TRUE(containsOperator(results, "turret-subsys-target-disable"));
}

TEST(SexpHelpIndex, MultiWordDescriptionQueryFindsOperatorByHelpText)
{
	sexp::SexpHelpIndex index;
	index.build();

	// Neither word is a literal substring of the operator name in this order, so this only
	// succeeds if the word-level search is matching against Sexp_help's description text too,
	// not just the operator name.
	const auto results = index.query("prevent turret targeting subsystem");
	EXPECT_TRUE(containsOperator(results, "turret-subsys-target-disable"));
}

TEST(SexpHelpIndex, SingleTypoStillFindsOperatorByName)
{
	sexp::SexpHelpIndex index;
	index.build();

	// "disbale" is one transposition off from "disable" (see SingleWordNameMatchFindsOperator
	// for why a distinctive word is used rather than a very common one like "turret").
	const auto results = index.query("disbale");
	EXPECT_TRUE(containsOperator(results, "turret-subsys-target-disable"));
}

TEST(SexpHelpIndex, EmptyQueryReturnsNoResults)
{
	sexp::SexpHelpIndex index;
	index.build();

	EXPECT_TRUE(index.query("").empty());
	EXPECT_TRUE(index.query("   ").empty());
}

TEST(SexpHelpIndex, ExactNameMatchOutranksFuzzyOrHelpTextOnlyMatches)
{
	sexp::SexpHelpIndex index;
	index.build();

	const auto results = index.query("turret-subsys-target-disable");
	ASSERT_FALSE(results.empty());
	EXPECT_EQ(Operators[results.front().op_index].text, "turret-subsys-target-disable");
}

namespace {

int findOpIndex(const char* opName)
{
	for (size_t i = 0; i < Operators.size(); ++i) {
		if (Operators[i].text == opName)
			return static_cast<int>(i);
	}
	return -1;
}

} // namespace

// Regression test for a real bug found via manual qtFRED testing: "default" matches 41
// operators globally (do-nothing ranks last among them, since its match is a generic, low-
// specificity mention rather than its name). A caller restricted to a small context (e.g. a
// SEXP tree node where do-nothing is one of only a few valid choices) must still find it,
// which requires the allowed-operator restriction to apply *before* the top-N cutoff.
TEST(SexpHelpIndex, AllowedOpsRestrictionAppliesBeforeTruncationNotAfter)
{
	sexp::SexpHelpIndex index;
	index.build();

	const int doNothingIndex = findOpIndex("do-nothing");
	ASSERT_GE(doNothingIndex, 0);

	// Unrestricted: do-nothing exists in the full ranking, but is not in the top 5.
	const auto unrestricted = index.query("default", /*max_results=*/5);
	EXPECT_FALSE(containsOperator(unrestricted, "do-nothing"));

	// Restricted to a tiny context containing only do-nothing plus one unrelated operator:
	// it must now appear, because the restriction excludes the higher-scoring operators from
	// contention entirely, rather than them simply filling up the top-N before do-nothing is
	// ever considered.
	SCP_unordered_set<int> allowed = {doNothingIndex};
	const int otherIndex = findOpIndex("ship-create");
	ASSERT_GE(otherIndex, 0);
	allowed.insert(otherIndex);

	const auto restricted = index.query("default", /*max_results=*/5, &allowed);
	EXPECT_TRUE(containsOperator(restricted, "do-nothing"));

	// And an operator outside the allowed set must never be returned, even if it would have
	// scored far higher unrestricted.
	EXPECT_FALSE(containsOperator(restricted, "tech-reset-to-default"));
}

// Regression test for a second real bug found via manual qtFRED testing: even with the
// allowed_ops restriction above, the UI caller passed a small fixed max_results (20) alongside
// the restriction. An action-list node's valid-operator set is often dozens of other action/
// condition operators that all happen to share a generic word like "default" too, so do-nothing
// (a low-specificity match) can still rank near the bottom *within* the restricted set and get
// cut by a small fixed cap -- the cap must scale with (or be removed relative to) the size of
// the already-small restricted pool, not stay fixed regardless of how large that pool is.
TEST(SexpHelpIndex, SmallFixedCapCanStillDropLowRankedMatchWithinRestrictedPool)
{
	sexp::SexpHelpIndex index;
	index.build();

	const int doNothingIndex = findOpIndex("do-nothing");
	ASSERT_GE(doNothingIndex, 0);

	// Build a restricted pool mirroring the real scenario: every operator that matches "default"
	// at all (so the restriction doesn't shrink the pool), which is more than a small fixed cap.
	const auto unrestricted = index.query("default", /*max_results=*/1000);
	ASSERT_GT(unrestricted.size(), 20u) << "test assumption: more than 20 operators match 'default'";

	SCP_unordered_set<int> allowed;
	for (const auto& r : unrestricted)
		allowed.insert(r.op_index);

	// Capping by the restricted pool's own size (the fix) must not drop it. (A fixed cap of 20
	// mirroring the old UI bug would also often drop it here, but do-nothing's score ties with
	// every other operator mentioning "default" once, so whether a fixed cap drops it depends on
	// unordered_map's iteration order -- not asserted here to avoid a flaky test.)
	const auto uncapped = index.query("default", allowed.size(), &allowed);
	EXPECT_TRUE(containsOperator(uncapped, "do-nothing"));
}
