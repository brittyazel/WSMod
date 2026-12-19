// process - facts about this process
//
// The command line it was started with, the machine's physical and logical CPUs, and how many workers the game's job
// system was given (so other features can match it).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PROCESS_H
#define WSMOD_PROCESS_H

#include <stdint.h>
#include <wchar.h>

/// Call to read the command line the process was really started with. Note that once a feature overrides what
/// the game sees, this still returns the real line.
///
/// @return The command line, as GetCommandLineW gives it (owned by the process; do not free it).
[[nodiscard]] const wchar_t* wsmod_process_command_line();

/// Call to count the machine's physical cores (each core once, however many threads it runs).
///
/// @return The number of cores, or 0 if Windows cannot tell.
[[nodiscard]] uint32_t wsmod_process_physical_cores();

/// Call to count the machine's logical CPUs, as GetSystemInfo reports them (what the game sizes its job system by).
///
/// @return The number, at least 1.
[[nodiscard]] uint32_t wsmod_process_logical_cpus();

/// Call once, at startup, with how many worker threads the game's job system will get (job_workers does, when it is
/// on), before the features that read wsmod_process_job_workers are applied.
///
/// @param workers  The count; 0 is ignored.
void wsmod_process_set_job_workers(uint32_t workers);

/// Call to learn how many worker threads job_workers gives the game's job system.
///
/// @return The count, or 0 if job_workers did not say (it is off, or could not change the job system).
[[nodiscard]] uint32_t wsmod_process_job_workers();

#endif
