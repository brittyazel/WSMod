// job_system - how many worker threads the game's job system was given, and the thread counts that follow it
//
// job_workers decides the count at startup; the performance features with a `threads` setting (parallel_draws,
// occlusion_cull, texture_jobs) size their own work by it when it is `auto`, and lod always. Features never include
// each other, so the count is kept here: job_workers runs first (performance/registry.c), says it, and the others
// read it.
//
// One rule for every `threads` setting: it counts the main thread. `auto` is as many threads as the job system has
// workers, so with 8 workers a feature's work runs on the main thread and 7 threads of WSMod's, and adds no thread
// beyond what the job system already has.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_JOB_SYSTEM_H
#define WSMOD_JOB_SYSTEM_H

#include <stdint.h>

/// The most worker threads the game's job system starts (its own limit), and the most a feature's `threads` can give
/// its work, the main thread counted. (A worker pool's own cap, its threads not counting the caller, is one more, so
/// it never refuses what this allows.)
#define WSMOD_JOB_SYSTEM_MAX_THREADS 32

/// Call once, at startup, with how many worker threads the game's job system will get (job_workers does, when it is
/// on), before the features that read wsmod_job_system_workers are applied.
///
/// @param workers  The count; 0 is ignored.
void wsmod_job_system_set_workers(uint32_t workers);

/// Call to learn how many worker threads job_workers gives the game's job system.
///
/// @return The count, or 0 if job_workers did not say (it is off, or could not change the job system).
[[nodiscard]] uint32_t wsmod_job_system_workers();

/// Call with a feature's `threads` setting to learn how many threads its work runs on, the main thread counted: start
/// one less of your own. Call after job_workers has been applied (wsmod_job_system_set_workers).
///
/// @param automatic     `threads = auto`: as many as the job system has workers (wsmod_job_system_workers), or the
///                      game's own count, one per logical CPU, when job_workers did not set them.
/// @param threads       Otherwise: the number set (at least 1).
/// @param logical_cpus  The machine's logical CPUs.
/// @return The count: at least 1 (the main thread alone), at most `logical_cpus` and WSMOD_JOB_SYSTEM_MAX_THREADS
///         (a larger number is capped, never refused).
[[nodiscard]] uint32_t wsmod_job_system_threads(bool automatic, uint32_t threads, uint32_t logical_cpus);

#endif
