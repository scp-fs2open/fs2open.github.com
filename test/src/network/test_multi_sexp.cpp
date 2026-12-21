#include "globalincs/pstypes.h"
#include "network/multi_sexp.h"

#include <gtest/gtest.h>

namespace {

// one entry as the server writes it: operator, argument byte count, the argument bytes, the end marker
void add_entry(SCP_vector<ubyte>& packet, const int op, const SCP_vector<ubyte>& args)
{
	const int op_wire = INTEL_INT(op);
	const short count_wire = INTEL_SHORT(static_cast<short>(args.size()));
	const auto op_bytes = reinterpret_cast<const ubyte*>(&op_wire);
	const auto count_bytes = reinterpret_cast<const ubyte*>(&count_wire);

	packet.insert(packet.end(), op_bytes, op_bytes + sizeof(op_wire));
	packet.insert(packet.end(), count_bytes, count_bytes + sizeof(count_wire));
	packet.insert(packet.end(), args.begin(), args.end());
	packet.push_back(255);
}

} // namespace

// a client that cannot apply one entry must still be in step for the entries after it
TEST(SexpNetworkPacket, a_discarded_entry_costs_only_that_entry)
{
	const int unknown_op = 0x7ffffff0;
	const int next_op = 0x7ffffff1;

	SCP_vector<ubyte> bytes;
	add_entry(bytes, unknown_op, {1, 2, 3});
	add_entry(bytes, next_op, {});

	sexp_network_packet packet;
	packet.set_data(bytes.data(), static_cast<int>(bytes.size()));

	EXPECT_EQ(packet.get_next_operator(), unknown_op);
	packet.sexp_discard_operator();
	packet.finished_callback();
	ASSERT_EQ(packet.sexp_bytes_left, MIN_SEXP_PACKET_SIZE);

	EXPECT_EQ(packet.get_next_operator(), next_op);
	packet.finished_callback();
	EXPECT_EQ(packet.sexp_bytes_left, 0);
}
