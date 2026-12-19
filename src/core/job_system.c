// job_system.c - the job system's worker count, as job_workers said it (see job_system.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "job_system.h"

/// The job system's worker count, once job_workers has said it; 0 until then (startup only, on the main thread).
static uint32_t g_workers;

/// Stores the count in g_workers, unless it is 0.
void wsmod_job_system_set_workers(const uint32_t workers) {
    if (workers != 0) {
        g_workers = workers;
    }
}

/// Returns g_workers.
uint32_t wsmod_job_system_workers() {
    return g_workers;
}
