#pragma once

// Checkpoint files.  Each pilot has one file per mission, holding all checkpoints saved in that mission under their
// index: data/players/<callsign>.<mission>.chk, or <callsign>.<mission>.sim.chk outside a campaign.

#include "checkpoint/codec.h"

namespace checkpoint {

// Stores a checkpoint under an index, replacing what was stored there.  Returns false if the file couldn't be written.
bool store_save(int index, const Buffer& buffer);

// Reads the checkpoint stored under an index.  Returns false if there is none.
bool store_load(int index, Buffer& buffer);

// Reads all checkpoints of the current mission, by index.
void store_load_all(SCP_map<int, Buffer>& slots);

// The indices stored in a mission's file.  The mission may be given with or without its extension.
SCP_vector<int> store_indices(const char* mission);

// Removes the checkpoint stored under an index, or the whole file if index is negative.
void store_clear(int index);

// Removes all checkpoint files of a pilot, e.g. when the pilot is deleted.
void store_delete_pilot_files(const char* callsign);

} // namespace checkpoint
