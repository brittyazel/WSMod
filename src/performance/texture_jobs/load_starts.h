// load_starts - texture_jobs' starting of the game's texture loads on a thread of WSMod's, so a newly entered place
// does not hold up the main thread
//
// Running into a place for the first time in a session makes the game start up to about 1,400 texture loads a second,
// all on the main thread. Starting one (the loader's start, FUN_1402aebb0: open the archive file, ask for the header,
// make the job that reads it) took about 140 us, most of it waiting for the job system's lock; with texture_jobs'
// light jobs it is about 35-60 us, all of it on the main thread. See docs/first-visit-stutter.md.
//
// This hooks the loader's start and hands it, with the loader (a reference of our own) and a copy of the file name,
// to a thread of ours, which runs the game's own start: the main thread goes on at once. The loader exists already
// and looks like one still loading (its three stage counts are 1 from its constructor). One thing must not see that
// state: the loader's readiness check (FUN_1402b1ae0) skips the stages that have no job yet, so before the start has
// run it would answer "ready". It is hooked too: for a loader still queued it answers "not ready" when the caller may
// not wait (budget 0, as nearly every caller), and otherwise runs the start itself, on the caller's thread, and then
// checks as the game would; if our thread is running it already, it waits for it within the caller's budget, and
// answers "not ready" when the budget runs out, as the game's check does. A loader the game has let go of before its
// start ran (only our reference left) is not started: it is released, which with no jobs never waits.
//
// The file wsmod\texture_starts_off makes new starts run on the caller's thread again while it exists.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXTURE_JOBS_LOAD_STARTS_H
#define WSMOD_TEXTURE_JOBS_LOAD_STARTS_H

#include <stdint.h>

/// The game's budget helper (FUN_14001c520), which texture_jobs finds: how long a wait with a game budget (milliseconds
/// at +0, the start's performance-counter time at +8) may still last. It marks a used-up budget used up (0 at +0).
///
/// @param budget  The budget.
/// @return -1 for no limit, 0 when used up, else the milliseconds left.
typedef int32_t WSModGameBudgetLeft(void* budget);

/// Call to check that the loader's start and readiness check are the build this knows.
///
/// @return True if both are.
[[nodiscard]] bool wsmod_load_starts_known();

/// Call once, after wsmod_load_starts_known, to start our thread and hook the start and the readiness check.
///
/// @param budget_left  The game's budget helper.
/// @param counting     Count and time the readiness checks' work for wsmod_load_starts_log_counts (debug_log_counts).
/// @return False if the thread or a hook could not be made: then the starts stay on the caller's thread.
[[nodiscard]] bool wsmod_load_starts_install(WSModGameBudgetLeft* budget_left, bool counting);

/// Call before the loader's header read (FUN_1402aee80), which is where a load's work begins, to count and time it.
///
/// @return What wsmod_load_starts_header_read_end needs; 0 when nothing is counted.
[[nodiscard]] int64_t wsmod_load_starts_header_read_begin();

/// Call after the header read, on the same thread. A read the game had held back (over its limit of loads under way)
/// is counted apart: the readiness check makes it, on whichever thread asks.
///
/// @param loader  The loader, still marked as the game marks it during the read.
/// @param start   What wsmod_load_starts_header_read_begin returned.
void wsmod_load_starts_header_read_end(const void* loader, int64_t start);

/// Call every 10 seconds (debug_log_counts) to log the counts since the last call and take them back to 0.
void wsmod_load_starts_log_counts();

#endif
