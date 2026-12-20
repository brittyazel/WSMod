// main_help - the main thread runs the job it waits for, instead of sleeping until a worker picks it up
//
// The game's job wait (FUN_1401c6420, build 16042) raises the awaited job's priority, then, on the main thread, sleeps
// on the job's event until a worker has run it. A worker thread waiting the same way helps instead (FUN_1401c7b70): it
// takes a job instance off the run queues and runs it while it waits; the main thread is not a worker, so it never
// does. Measured standing in a busy city spot: the world update (FUN_1403e85d0) waits ~60 ms of every second of the
// main thread on its group jobs while they are still queued, not picked up by any worker.
//
// This hooks the job wait. On the main thread, for a wait with no time limit on a job still queued, it raises the
// job's priority as the game's wait does, then does what the game's helping wait does: while the job is not done,
// it takes a token of the job system's semaphore without waiting (one token for each job instance queued; none left:
// every instance is taken, so it stops), takes the next instance under the job system's lock (FUN_1401d76e0, the
// instance count at +0x9c, the job taken off its queue with its last instance), and runs it with the main thread's
// record (FUN_1401c89c0, which reports it). Then the game's wait runs as before. A token taken with nothing to pick
// (only at shutdown) is given back: a worker woken to an empty queue stops for good.
//
// The file wsmod\main_helps_off leaves the waits to the game while it exists.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_JOB_WORKERS_MAIN_HELP_H
#define WSMOD_JOB_WORKERS_MAIN_HELP_H

/// Call once, from the feature's apply, on the game's main thread (the thread that applies the features): checks the
/// game's code and hooks the job wait.
///
/// @param log_counts  Every 10 seconds, log how many waits the main thread helped with and how much it ran.
/// @return False if the game's code is not the build this knows or the hook failed (the reason is logged).
[[nodiscard]] bool wsmod_main_help_install(bool log_counts);

#endif
