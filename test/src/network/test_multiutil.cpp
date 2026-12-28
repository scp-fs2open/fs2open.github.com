#include "ai/ai.h"
#include "globalincs/systemvars.h"
#include "network/multi.h"
#include "network/multimsgs.h"
#include "network/multiutil.h"
#include "object/object.h"
#include "physics/physics.h"
#include "playerman/player.h"
#include "ship/ship.h"

#include <gtest/gtest.h>

#include <array>
#include <utility>

class FindPlayerByCallsignTest : public ::testing::Test {
  protected:
	void SetUp() override
	{
		for (int i = 0; i < MAX_PLAYERS; ++i) {
			_saved_flags[i] = Net_players[i].flags;
			_saved_players[i] = Net_players[i].m_player;
			Net_players[i].flags = 0;
		}
	}

	void TearDown() override
	{
		for (int i = 0; i < MAX_PLAYERS; ++i) {
			Net_players[i].flags = _saved_flags[i];
			Net_players[i].m_player = _saved_players[i];
		}
	}

	static void add(int slot, int flags, player* pl, const char* callsign)
	{
		strcpy_s(pl->callsign, callsign);
		Net_players[slot].flags = flags;
		Net_players[slot].m_player = pl;
	}

	std::array<int, MAX_PLAYERS> _saved_flags{};
	std::array<player*, MAX_PLAYERS> _saved_players{};
};

TEST_F(FindPlayerByCallsignTest, skips_standalone_own_entry)
{
	player standalone_pl;
	player pilot_pl;
	add(1, NETINFO_FLAG_AM_MASTER | NETINFO_FLAG_CONNECTED, &standalone_pl, "server");
	add(2, NETINFO_FLAG_CONNECTED, &pilot_pl, "server");

	auto found = multi_find_player_by_callsign("server");
	EXPECT_EQ(found.first, 2);
	EXPECT_EQ(found.second, -1);
}

TEST_F(FindPlayerByCallsignTest, finds_listen_server_host)
{
	player host_pl;
	add(1, NETINFO_FLAG_AM_MASTER | NETINFO_FLAG_GAME_HOST | NETINFO_FLAG_CONNECTED, &host_pl, "Hostpilot");

	auto found = multi_find_player_by_callsign("Hostpilot");
	EXPECT_EQ(found.first, 1);
	EXPECT_EQ(found.second, -1);
}

class NewPlayerIdTest : public ::testing::Test {
  protected:
	void SetUp() override
	{
		_saved_id_num = Multi_id_num;

		for (int i = 0; i < MAX_PLAYERS; ++i) {
			_saved_flags[i] = Net_players[i].flags;
			_saved_ids[i] = Net_players[i].player_id;
			Net_players[i].flags = 0;
		}
	}

	void TearDown() override
	{
		Multi_id_num = _saved_id_num;

		for (int i = 0; i < MAX_PLAYERS; ++i) {
			Net_players[i].flags = _saved_flags[i];
			Net_players[i].player_id = _saved_ids[i];
		}
	}

	static void add(int slot, int flags, short player_id)
	{
		Net_players[slot].flags = flags;
		Net_players[slot].player_id = player_id;
	}

	short _saved_id_num = 0;
	std::array<int, MAX_PLAYERS> _saved_flags{};
	std::array<short, MAX_PLAYERS> _saved_ids{};
};

// the id counter starts over after 20000 while the server and long-connected players still hold low ids
TEST_F(NewPlayerIdTest, skips_ids_of_connected_players_after_wrap)
{
	Multi_id_num = 20000;
	add(0, NETINFO_FLAG_CONNECTED, 0);
	add(3, NETINFO_FLAG_CONNECTED, 1);
	add(4, 0, 2);

	EXPECT_EQ(multi_get_new_id(), 20000);
	EXPECT_EQ(multi_get_new_id(), 2);
}

TEST(NonPermanentSignatureAfter, wraps_like_multi_set_network_signature)
{
	EXPECT_EQ(multi_non_permanent_signature_after(NPERM_SIG_MIN, 5), NPERM_SIG_MIN + 5);
	EXPECT_EQ(multi_non_permanent_signature_after(NPERM_SIG_MAX, 0), NPERM_SIG_MAX);
	EXPECT_EQ(multi_non_permanent_signature_after(NPERM_SIG_MAX, 1), NPERM_SIG_MIN);
	EXPECT_EQ(multi_non_permanent_signature_after(NPERM_SIG_MAX - 1, 3), NPERM_SIG_MIN + 1);
}

// ships faster than 128 m/s (common in mods) must reach clients at their real speed
TEST(VelocityPacking, fast_ship_round_trips)
{
	matrix orient = vmd_identity_matrix;
	physics_info sent, received;
	sent.vel = {{{-180.0f, 150.0f, 230.0f}}};

	ubyte data[16] = {};
	int written = multi_pack_unpack_vel(1, data, &orient, &sent);
	int read = multi_pack_unpack_vel(0, data, &orient, &received);
	EXPECT_EQ(written, read);

	EXPECT_NEAR(received.vel.xyz.x, -180.0f, 0.1f);
	EXPECT_NEAR(received.vel.xyz.y, 150.0f, 0.1f);
	EXPECT_NEAR(received.vel.xyz.z, 230.0f, 0.1f);
}

// faster than the fields hold: clamped at the edge, not wrapped around to the other sign
TEST(VelocityPacking, too_fast_clamps)
{
	matrix orient = vmd_identity_matrix;
	physics_info sent, received;

	for (float speed : {300.0f, -300.0f}) {
		sent.vel = {{{speed, speed, speed}}};

		ubyte data[16] = {};
		multi_pack_unpack_vel(1, data, &orient, &sent);
		multi_pack_unpack_vel(0, data, &orient, &received);

		EXPECT_NEAR(received.vel.xyz.x, (speed > 0) ? 255.94f : -256.0f, 0.01f);
		EXPECT_NEAR(received.vel.xyz.y, (speed > 0) ? 255.94f : -256.0f, 0.01f);
		EXPECT_NEAR(received.vel.xyz.z, (speed > 0) ? 255.97f : -256.0f, 0.01f);
	}
}

class LeavePacketTest : public ::testing::Test {
  protected:
	void SetUp() override
	{
		_saved_net_player = Net_player;
		for (int i = 0; i < MAX_PLAYERS; ++i) {
			_saved_flags[i] = Net_players[i].flags;
			_saved_ids[i] = Net_players[i].player_id;
			_saved_players[i] = Net_players[i].m_player;
			Net_players[i].flags = 0;
			Net_players[i].player_id = static_cast<short>(i);
		}
		Net_players[0].flags = NETINFO_FLAG_AM_MASTER | NETINFO_FLAG_CONNECTED;
		Net_players[1].flags = NETINFO_FLAG_CONNECTED;
		Net_players[2].flags = NETINFO_FLAG_CONNECTED;
		// past the checks the handler reads each connected player's callsign
		for (int i = 0; i < 3; ++i) {
			strcpy_s(_players[i].callsign, "pilot");
			Net_players[i].m_player = &_players[i];
		}
		Net_player = &Net_players[0];
	}

	void TearDown() override
	{
		for (int i = 0; i < MAX_PLAYERS; ++i) {
			Net_players[i].flags = _saved_flags[i];
			Net_players[i].player_id = _saved_ids[i];
			Net_players[i].m_player = _saved_players[i];
		}
		Net_player = _saved_net_player;
	}

	// returns the bytes the handler consumed, so the caller can check it still skips the whole packet
	static int receive_leave(short deader_id, short sender_id)
	{
		ubyte data[4] = {LEAVE_GAME, 0xff, 0, 0};
		short swap = INTEL_SHORT(deader_id);
		memcpy(data + 2, &swap, sizeof(swap));
		header hinfo{};
		hinfo.id = sender_id;
		process_leave_game_packet(data, &hinfo, true);
		return hinfo.bytes_processed;
	}

	net_player* _saved_net_player = nullptr;
	std::array<int, MAX_PLAYERS> _saved_flags{};
	std::array<short, MAX_PLAYERS> _saved_ids{};
	std::array<player*, MAX_PLAYERS> _saved_players{};
	std::array<player, 3> _players{};
};

// a client may only say that it is leaving; the server must not drop someone else on its word
TEST_F(LeavePacketTest, master_ignores_leave_for_another_player)
{
	EXPECT_EQ(receive_leave(1, 2), 4);
	EXPECT_TRUE(MULTI_CONNECTED(Net_players[1]));
}

// the server sends from slot 0 and the packet lands in client slot 1's reliable buffer
class AiInfoUpdatePacketTest : public ::testing::Test {
  protected:
	void SetUp() override
	{
		_saved_game_mode = Game_mode;
		_saved_net_player = Net_player;
		for (int i = 0; i < 2; ++i) {
			_saved_flags[i] = Net_players[i].flags;
		}
		Game_mode = GM_MULTIPLAYER;
		Net_players[0].flags = NETINFO_FLAG_AM_MASTER | NETINFO_FLAG_CONNECTED;
		Net_players[1].flags = NETINFO_FLAG_CONNECTED;
		Net_players[1].s_info.reliable_buffer_size = 0;
		Net_player = &Net_players[0];

		_saved_obj_type = Objects[0].type;
		_saved_obj_instance = Objects[0].instance;
		_saved_obj_net_signature = Objects[0].net_signature;
		Objects[0].type = OBJ_SHIP;
		Objects[0].instance = 0;
		Objects[0].net_signature = 1234;

		_saved_ai_index = Ships[0].ai_index;
		_saved_ship_flags = Ships[0].flags;
		Ships[0].ai_index = 0;
		Ships[0].flags.reset();

		_saved_active_goal = Ai_info[0].active_goal;
		_saved_goal = Ai_info[0].goals[0];
		Ai_info[0].active_goal = 0;
	}

	void TearDown() override
	{
		Ai_info[0].active_goal = _saved_active_goal;
		Ai_info[0].goals[0] = _saved_goal;
		Ships[0].ai_index = _saved_ai_index;
		Ships[0].flags = _saved_ship_flags;
		Objects[0].type = _saved_obj_type;
		Objects[0].instance = _saved_obj_instance;
		Objects[0].net_signature = _saved_obj_net_signature;

		Net_players[1].s_info.reliable_buffer_size = 0;
		for (int i = 0; i < 2; ++i) {
			Net_players[i].flags = _saved_flags[i];
		}
		Net_player = _saved_net_player;
		Game_mode = _saved_game_mode;
	}

	// returns how many bytes were sent and how many the receiver consumed
	static std::pair<int, int> send_and_receive()
	{
		send_ai_info_update_packet(&Objects[0], AI_UPDATE_ORDERS);
		int sent = Net_players[1].s_info.reliable_buffer_size;

		header hinfo{};
		process_ai_info_update_packet(Net_players[1].s_info.reliable_buffer, &hinfo);
		return {sent, hinfo.bytes_processed};
	}

	int _saved_game_mode = 0;
	net_player* _saved_net_player = nullptr;
	std::array<int, 2> _saved_flags{};
	char _saved_obj_type = OBJ_NONE;
	int _saved_obj_instance = -1;
	ushort _saved_obj_net_signature = 0;
	int _saved_ai_index = -1;
	flagset<Ship::Ship_Flags> _saved_ship_flags;
	int _saved_active_goal = AI_ACTIVE_GOAL_NONE;
	ai_goal _saved_goal;
};

// the packet is on the reliable stream, so a receiver that reads more or less than was sent misreads every packet after it
TEST_F(AiInfoUpdatePacketTest, receiver_reads_what_sender_writes)
{
	auto& goal = Ai_info[0].goals[0];
	ai_goal_reset(&goal, true, AI_GOAL_CHASE_WING, -1);
	goal.target_name = "Test wing";
	goal.priority = 50;

	auto sizes = send_and_receive();
	EXPECT_GT(sizes.first, 0);
	EXPECT_EQ(sizes.second, sizes.first);
}

TEST_F(AiInfoUpdatePacketTest, receiver_reads_what_sender_writes_for_dock)
{
	auto& goal = Ai_info[0].goals[0];
	ai_goal_reset(&goal, true, AI_GOAL_DOCK, -1);
	goal.target_name = "Test dockee";
	goal.docker.index = 1;
	goal.dockee.index = 2;
	goal.flags.set(AI::Goal_Flags::Docker_index_valid);
	goal.flags.set(AI::Goal_Flags::Dockee_index_valid);

	auto sizes = send_and_receive();
	EXPECT_GT(sizes.first, 0);
	EXPECT_EQ(sizes.second, sizes.first);
}
