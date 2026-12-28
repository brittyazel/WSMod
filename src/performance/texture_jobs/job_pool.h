// job_pool - the threads the light jobs' work runs on, and what light jobs need of the system and the game
//
// A light function job whose turn has come is queued here, and the next free thread calls its work as a worker of the
// game's would: with the job in the thread's record of the job system, where the game's texture code looks for it. The
// rest is what light_job asks of its host: memory, sleeping and waking on a job's state, and the time left of a wait.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXTURE_JOBS_JOB_POOL_H
#define WSMOD_TEXTURE_JOBS_JOB_POOL_H

#include <stdint.h>

/// Call first to find what the pool needs of the game and of the system. Changes nothing; logs what is missing.
///
/// @return False if the game is not the build this knows, or the system has no WaitOnAddress (before Windows 8).
[[nodiscard]] bool wsmod_job_pool_find();

/// Call once, after wsmod_job_pool_find, to start the threads. Light jobs can be made from then on.
///
/// @param threads     How many.
/// @param track_ages  Whether light jobs are kept in a list with their ages (debug_check).
/// @return How many were started. If none was, that is logged.
[[nodiscard]] uint32_t wsmod_job_pool_start(uint32_t threads, bool track_ages);

/// Call to tell whether the calling thread is one of the pool's: then it is running a light job's work.
///
/// @return It.
[[nodiscard]] bool wsmod_job_pool_is_thread();

#endif
