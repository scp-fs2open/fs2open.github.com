#include "cfile/cfile.h"
#include "network/multi.h"
#include "network/multi_xfer.h"
#include "network/multiutil.h"
#include "network/psnet2.h"

#include "util/FSTestFixture.h"

// not in the header, since only multi_xfer.cpp needs it
void multi_xfer_process_header(ubyte* data, PSNET_SOCKET_RELIABLE who, ushort sig, char* filename, int file_size, ushort file_checksum);

class MultiXferTest : public test::FSTestFixture {
  public:
	MultiXferTest() : test::FSTestFixture(INIT_CFILE) { pushModDir("network"); }

  protected:
	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		multi_xfer_init(nullptr);
	}

	void TearDown() override
	{
		multi_xfer_reset();
		test::FSTestFixture::TearDown();
	}

	static int send(const char* name)
	{
		SCP_string buffer = name;
		return multi_xfer_send_file(PSNET_INVALID_SOCKET, buffer.data(), CF_TYPE_MISSIONS);
	}
};

TEST_F(MultiXferTest, filenames)
{
	for (const char* name : {"mission.fs2", "MISSION.FS2", "pilot 1.pcx", "PILOT.PCX", "a..b.fs2", "caf\xc3\xa9.fs2", "1234567890123456789012345678.fs2"}) {
		EXPECT_TRUE(multi_xfer_filename_allowed(name)) << name;
	}

	// not a plain name
	for (const char* name : {"/mission.fs2", "\\mission.fs2", "sub/mission.fs2", "sub\\mission.fs2", "../mission.fs2", "..\\mission.fs2", "C:\\mission.fs2", "C:mission.fs2", "name:mission.fs2", "12345678901234567890123456789.fs2"}) {
		EXPECT_FALSE(multi_xfer_filename_allowed(name)) << name;
	}

	// not a kind of file that is transferred
	for (const char* name : {"", ".", "..", "mission", "mission.fs2.exe", "mission.fs2.", "mission.fs2 ", "pilot.pcx.dll"}) {
		EXPECT_FALSE(multi_xfer_filename_allowed(name)) << name;
	}
}

TEST_F(MultiXferTest, sendOnlyPlainNames)
{
	EXPECT_GE(send("xfer.fs2"), 0);

	// the same file, so only the name check can refuse it
	auto file = cfopen("../missions/xfer.fs2", "rb", CF_TYPE_MISSIONS);
	ASSERT_NE(nullptr, file);
	cfclose(file);
	EXPECT_EQ(-1, send("../missions/xfer.fs2"));
}

TEST_F(MultiXferTest, receiveOnlyPlainNames)
{
	// the game asks this function what to do with a file, once the name is accepted. Refusing it here keeps the test from writing one
	static int asked;
	asked = 0;
	multi_xfer_init([](int handle) {
		asked++;
		multi_xfer_xor_flags(handle, MULTI_XFER_FLAG_REJECT);
	});

	SCP_string name = "new.fs2";
	multi_xfer_process_header(nullptr, PSNET_INVALID_SOCKET, 0, name.data(), 1, 0);
	EXPECT_EQ(1, asked);

	name = "../missions/new.fs2";
	multi_xfer_process_header(nullptr, PSNET_INVALID_SOCKET, 0, name.data(), 1, 0);
	EXPECT_EQ(1, asked);
}

TEST_F(MultiXferTest, serverTakesNoMissions)
{
	multi_xfer_init(multi_file_xfer_notify);
	Net_player = &Net_players[0];
	Net_player->flags = NETINFO_FLAG_AM_MASTER;
	Net_player->state = NETPLAYER_STATE_JOINED;
	Net_player->s_info.xfer_handle = -1;

	SCP_string name = "new.fs2";
	multi_xfer_process_header(nullptr, PSNET_INVALID_SOCKET, 0, name.data(), 1, 0);

	// a refused transfer leaves no entry behind, and a mission that is accepted changes the other two
	EXPECT_EQ(-1, multi_xfer_lookup("new.fs2"));
	EXPECT_EQ(NETPLAYER_STATE_JOINED, Net_player->state);
	EXPECT_EQ(-1, Net_player->s_info.xfer_handle);

	Net_player->flags = 0;
	Net_player = nullptr;
}
