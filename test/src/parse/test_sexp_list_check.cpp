#include "ai/ailua.h"
#include "parse/sexp.h"
#include "parse/sexp/LuaAISEXP.h"
#include "parse/sexp/sexp_lookup.h"
#include "util/FSTestFixture.h"

#include <gtest/gtest.h>

namespace {

class StubSEXP : public sexp::DynamicSEXP {
	bool _runs_on_clients;

  public:
	StubSEXP(const SCP_string& name, bool runs_on_clients) : DynamicSEXP(name), _runs_on_clients(runs_on_clients) {}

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
		return _runs_on_clients;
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

TEST_F(SexpListCheck, ordinaryDynamicSexpsNeedNoMatch)
{
	sexp::add_dynamic_sexp(std::make_unique<StubSEXP>("test-plain", false));
	EXPECT_FALSE(sexp::dynamic_sexps_must_match(true));
	EXPECT_FALSE(sexp::dynamic_sexps_must_match(false));
}

// a client whose own mod has such a SEXP must still be able to join a server that has none
TEST_F(SexpListCheck, sexpThatRunsOnClientsNeedsAMatchOnlyWhenTheServerHasIt)
{
	sexp::add_dynamic_sexp(std::make_unique<StubSEXP>("test-on-clients", true));
	EXPECT_TRUE(sexp::dynamic_sexps_must_match(true));
	EXPECT_FALSE(sexp::dynamic_sexps_must_match(false));
}

TEST_F(SexpListCheck, luaAiSexpNeedsAMatchOnEitherSide)
{
	// the AI mode list has no way to remove an entry, so what it refers to has to outlive the test
	static const sexp::LuaAISEXP ai_sexp("test-ai");

	// the other tests here use only the first ID, so the AI mode this leaves behind can't reach them
	sexp::add_dynamic_sexp(std::make_unique<StubSEXP>("test-plain", false));
	const int op = sexp::add_dynamic_sexp(std::make_unique<StubSEXP>("test-ai", false));
	ai_lua_add_mode(op, {ai_sexp, false, ""});

	EXPECT_TRUE(sexp::dynamic_sexps_must_match(true));
	EXPECT_TRUE(sexp::dynamic_sexps_must_match(false));
}
