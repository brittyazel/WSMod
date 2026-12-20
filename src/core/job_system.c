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

/// Takes the setting, or for auto the job system's workers (the cap when job_workers did not set them), and keeps it
/// between 1 and the cap: the logical CPUs, at most WSMOD_JOB_SYSTEM_MAX_THREADS.
uint32_t wsmod_job_system_threads(const bool automatic, const uint32_t threads, const uint32_t logical_cpus) {
    const uint32_t cap = logical_cpus < WSMOD_JOB_SYSTEM_MAX_THREADS ? logical_cpus : WSMOD_JOB_SYSTEM_MAX_THREADS;
    uint32_t wanted = threads;
    if (automatic) {
        wanted = g_workers != 0 ? g_workers : cap;
    }
    if (wanted > cap) {
        wanted = cap;
    }
    return wanted != 0 ? wanted : 1;
}
