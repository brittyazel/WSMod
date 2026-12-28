// job_log - what debug_log_counts and debug_check write into the log, every ten seconds
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXTURE_JOBS_JOB_LOG_H
#define WSMOD_TEXTURE_JOBS_JOB_LOG_H

/// Call once, if either is asked for, to start the thread that logs. Without it nothing is logged, which is said.
///
/// @param counts  Log how many light jobs were made (debug_log_counts).
/// @param check   Log the light jobs older than ten seconds (debug_check); wsmod_job_pool_start must track their ages.
void wsmod_job_log_start(bool counts, bool check);

#endif
