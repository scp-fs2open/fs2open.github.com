#pragma once

#include "globalincs/pstypes.h"
#include "globalincs/systemvars.h"
#include "io/timer.h"
#include "math/vecmat.h"
#include <climits>
#include <array>


// How far behind a source's newest packet the playback clock sits.  It must exceed an object's update interval, or the
// object dead reckons, and stay under (PACKET_INFO_LIMIT - 1) times it, or the object holds at its oldest packet; it is
// sized against Multi_oo_target_update_times, the fastest table.
constexpr int MULTI_INTERP_BUFFER_MS = 150;

// How long a window of packets to gather before re-aiming the servo, in milliseconds.
constexpr int MULTI_CLOCK_WINDOW_MS = 1000;

// Early windows are short and snap rather than slew: skew measured while both machines settle out of mission load
// is far from its steady value, and slewing onto it costs seconds of dead reckoning.
constexpr int MULTI_CLOCK_ACQUIRE_WINDOW_MS = 250;
constexpr int MULTI_CLOCK_ACQUIRE_WINDOWS = 8;

// A correction larger than this means the source's clock jumped (restart, in-game join, a long stall): snap to it.
constexpr int MULTI_CLOCK_SNAP_THRESHOLD_MS = 1000;


class multiplayer_timing_info {
private:
	TIMESTAMP _start_time;		// when did the multiplayer mission start
	int _current_time;		// time delta, how much time has passed since it started on the local instance?
	int _last_time;		// time delta, how much time passed, last frame? Useful when switching back from simulation mode to interpolation
	double _current_time_precise;	// _current_time in fractions of a millisecond
	double _frame_ms;				// length of the last frame in fractions of a millisecond
	std::uint64_t _last_frame_microseconds;	// mission time at the last update, from the microsecond clock
	int _skipped_time;		// time delta, how much has time this instance has "skipped" because it is falling behind the server
									// getting behind the server like that *should* be exceedingly rare, should always be 0 on server

	int _proposed_skip_time; // until skip time is finalized, we need to

	bool _in_game_time_set;

	std::array<int, MAX_PLAYERS> _most_recent_frame;

	// Each machine starts its mission clock on its own, so a received timestamp cannot be compared with _current_time.
	// Per source (the server hears from every client), the offset that puts the local clock on that source's clock,
	// MULTI_INTERP_BUFFER_MS behind its newest packet.
	struct source_clock {
		bool acquired;			// have we heard from this source at all?
		int windows_closed;		// short snapping windows give way to long slewing ones
		int offset;				// applied, slewed offset. playback = _current_time + offset
		int target_offset;		// where the servo is heading
		double precise_offset;	// offset in fractions of a millisecond, see get_playback_time_precise()

		int window_min_skew;	// smallest (local - remote) seen in the window so far
		bool window_has_sample;
		int window_end;			// local time at which we re-aim
	};

	std::array<source_clock, MAX_PLAYERS> _source_clocks;

	// for in-game joiners, adjust local timing and then reset proposed time.
	void finalize_skip_time() { _skipped_time += _proposed_skip_time;  _proposed_skip_time = 0; }

	void reset_source_clocks();
	void update_source_clocks();

	static bool valid_source(int player_index) { return (player_index >= 0) && (player_index < MAX_PLAYERS); }

public:
	multiplayer_timing_info();

	// aka reset the class. Needs to be called every time the mission starts.
	void set_mission_start_time();

	// this was not part of the original design, but is useful when matching up
	// timestamps to what is kept internally in this class.
	int get_mission_start_time() { return _start_time.value(); }

	void update_current_time();

	int get_current_time() { return _current_time; }

	// Record that a packet stamped remote_time arrived from player_index.  Feeds the servo.
	void note_packet_time(int player_index, int remote_time);

	// Forget player_index's clock, for when a new player takes that Net_players slot.
	void reset_source_clock(int player_index);

	// Local time on player_index's clock, MULTI_INTERP_BUFFER_MS behind its newest packet.  Compare received
	// timestamps against this, not get_current_time().
	int get_playback_time(int player_index) const;

	// Same, for the previous frame.
	int get_playback_last_time(int player_index) const;

	// The playback clock in fractions of a millisecond, for interpolation.
	double get_playback_time_precise(int player_index) const;

	// Convert a timestamp received from player_index into the local _current_time that
	// corresponds to it.  Inverse of get_playback_time().
	int remote_time_to_local(int player_index, int remote_time) const;

	// Convert a local _current_time-relative value into player_index's clock, so it can
	// be compared against timestamps received from that source.
	int local_time_to_remote(int player_index, int local_time) const;

	// push local time forward or back on clients based on received server times
	// this will likely only ever be used for in-game joining, which is not ready.
	//void set_proposed_skip_time(int candidate) { _proposed_skip_time = candidate; }

	bool is_most_recent_frame(int player_index, int frame);

	void in_game_set_skip_time(float mission_time);
};

extern multiplayer_timing_info Multi_Timing_Info;
