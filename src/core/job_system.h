// job_system - how many worker threads the game's job system was given, for the features that match it
//
// job_workers decides the count at startup; parallel_draws and parallel_poses size their own thread pools by it when
// their `threads` is `auto`. Features never include each other, so the count is kept here: job_workers runs first
// (performance/registry.c), says it, and the others read it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_JOB_SYSTEM_H
#define WSMOD_JOB_SYSTEM_H

#include <stdint.h>

/// Call once, at startup, with how many worker threads the game's job system will get (job_workers does, when it is
/// on), before the features that read wsmod_job_system_workers are applied.
///
/// @param workers  The count; 0 is ignored.
void wsmod_job_system_set_workers(uint32_t workers);

/// Call to learn how many worker threads job_workers gives the game's job system.
///
/// @return The count, or 0 if job_workers did not say (it is off, or could not change the job system).
[[nodiscard]] uint32_t wsmod_job_system_workers();

#endif
