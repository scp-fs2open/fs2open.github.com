#include "parse/sexp.h"
#include "parse/sexp/sexp_lookup.h"
#include "util/FSTestFixture.h"

#include <gtest/gtest.h>

namespace {

class StubSEXP : public sexp::DynamicSEXP {
  public:
	explicit StubSEXP(const SCP_string& name) : DynamicSEXP(name) {}

	void initialize() override {}
	int getMinimumArguments() const override
	{
		return 0;
	}
	int getMaximumArguments() const override
	{
		return 0;
	}
	int getArgumentType(int /*argnum*/) const override
	{
		return OPF_NONE;
	}
	int execute(int /*node*/, int /*parent_node*/) override
	{
		return SEXP_TRUE;
	}
	bool runsOnClients() const override
	{
		return true;
	}
	int getReturnType() override
	{
		return OPR_NULL;
	}
	int getSubcategory() override
	{
		return OP_SUBCATEGORY_NONE;
	}
	int getCategory() override
	{
		return OP_CATEGORY_CHANGE;
	}
};

} // namespace

class SexpListCheck : public test::FSTestFixture {
	size_t _num_operators = 0;
	size_t _num_help = 0;

  public:
	SexpListCheck() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("sexp_list_check");
	}

  protected:
	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		_num_operators = Operators.size();
		_num_help = Sexp_help.size();
		sexp::dynamic_sexp_init();
	}

	void TearDown() override
	{
		sexp::dynamic_sexp_shutdown();
		Operators.erase(Operators.begin() + _num_operators, Operators.end());
		Sexp_help.erase(Sexp_help.begin() + _num_help, Sexp_help.end());
		test::FSTestFixture::TearDown();
	}
};

// a client whose own mod has such a SEXP must still be able to join a server that has none
TEST_F(SexpListCheck, sexpThatRunsOnClientsNeedsAMatchOnlyWhenTheServerHasIt)
{
	sexp::add_dynamic_sexp(std::make_unique<StubSEXP>("test-on-clients"));
	EXPECT_TRUE(sexp::dynamic_sexps_must_match(true));
	EXPECT_FALSE(sexp::dynamic_sexps_must_match(false));
}
