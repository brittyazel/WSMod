// work_log - debug_log_levels: what the main thread did of the game's jobs, and how long it took
//
// Counts for level_dispatch and main_help, logged together every 10 seconds. The main thread alone uses it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_JOB_WORKERS_WORK_LOG_H
#define WSMOD_JOB_WORKERS_WORK_LOG_H

#include <stdint.h>

/// Call once, from the feature's apply, when debug_log_levels is set. Without it nothing is counted.
void wsmod_work_log_start();

/// Call before reading the clock for one of the counts below.
///
/// @return Whether they are wanted (wsmod_work_log_start was called).
[[nodiscard]] bool wsmod_work_log_on();

/// Call after each level of the object update.
///
/// @param objects   How many objects the level has.
/// @param ran_here  Whether it ran on the main thread alone.
/// @param own       Ticks the main thread spent running the level (alone, or its share of a handed-off one).
/// @param wait      Ticks it then waited for the workers; 0 for a level it ran alone.
void wsmod_work_log_level(uint64_t objects, bool ran_here, int64_t own, int64_t wait);

/// Call after each job instance the main thread ran while it waited for a job.
///
/// @param awaited  Whether it was one of the job it waits for.
/// @param ticks    How long it took.
void wsmod_work_log_instance(bool awaited, int64_t ticks);

/// Call after each wait in which the main thread ran at least one instance.
void wsmod_work_log_helped_wait();

/// Call often: logs the counts, and starts them again, when 10 seconds have passed.
void wsmod_work_log_tick();

#endif
