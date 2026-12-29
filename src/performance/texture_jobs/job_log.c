// job_log.c - the debug logging of texture_jobs (see job_log.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "job_log.h"

#include "light_job.h"
#include "loader_jobs.h"

#include "../../platform/game/image.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>

/// How old a job must be for debug_check to report it.
static constexpr uint64_t OLD_JOB_MS = 10000;
/// How many old jobs debug_check describes each time.
static constexpr uint32_t OLD_JOBS_DESCRIBED = 5;

/// One old job, as debug_check describes it.
typedef struct {
    bool function; ///< a function job (else an object job)
    uint32_t rva; ///< its function, or its work object's class
    uint64_t age_ms;
    uint32_t state;
    int32_t references;
} OldJob;

/// What debug_check's walk over the live jobs gathers (under the live list's guard, so nothing is logged there).
typedef struct {
    uint64_t now;
    uint32_t old; ///< jobs older than OLD_JOB_MS
    uint32_t described; ///< of those, how many are in `jobs`
    OldJob jobs[OLD_JOBS_DESCRIBED];
} OldJobs;

/// Counts a job if it is old, and keeps the first few.
///
/// @param job      A live job.
/// @param context  The OldJobs.
static void visit_job(const WSModLightJob* job, void* context) {
    OldJobs* old = context;
    const uint64_t age_ms = wsmod_light_job_age_ms(job, old->now);
    if (age_ms < OLD_JOB_MS) {
        return;
    }
    old->old++;
    if (old->described < OLD_JOBS_DESCRIBED) {
        const bool function = job->kind == WSMOD_LIGHT_JOB_FUNCTION;
        const OldJob described = {
                .function = function,
                .rva = function
                           ? wsmod_game_image_rva_of((const void*)job->function)
                           : wsmod_game_image_rva_of(*(const void* const*)job->work),
                .age_ms = age_ms,
                .state = atomic_load(&job->state),
                .references = atomic_load(&job->references),
            };
        old->jobs[old->described] = described;
        old->described++;
    }
}

static bool g_counts;
static bool g_check;

/// Logs how many light jobs were made since the last time.
static void log_counts() {
    const WSModLoaderJobCounts made = wsmod_loader_jobs_take_counts();
    wsmod_log("texture_jobs: in 10 s, light jobs made: %u header reads and data reads, %u header jobs, %u decode jobs, "
              "%u texture makings; refused %u; live now %lld", made.reads, made.headers, made.decodes, made.makings,
              made.refused, (long long)wsmod_light_jobs_live());
}

/// Logs the old jobs, if there are any.
static void log_old_jobs() {
    OldJobs old = {.now = GetTickCount64()};
    wsmod_light_jobs_visit(visit_job, &old);
    for (uint32_t index = 0; index < old.described; index++) {
        const OldJob* job = &old.jobs[index];
        wsmod_log("texture_jobs: CHECK: a %s job (rva 0x%x) is %llu ms old, state %u, %d references",
                  job->function ? "function" : "object", job->rva, (unsigned long long)job->age_ms,
                  (unsigned)job->state, (int)job->references);
    }
    if (old.old != 0) {
        wsmod_log("texture_jobs: CHECK: %u light jobs older than %llu ms", old.old, (unsigned long long)OLD_JOB_MS);
    }
}

/// The logging thread: a thread of its own, so that nothing is logged while the game waits on a light job.
///
/// @param unused  Nothing.
/// @return Nothing: it runs until the game exits.
static DWORD WINAPI log_loop(void* unused) {
    (void)unused;
    for (;;) {
        Sleep(WSMOD_LOG_INTERVAL_MS);
        if (g_counts) {
            log_counts();
        }
        if (g_check) {
            log_old_jobs();
        }
    }
    return 0;
}

/// Starts log_loop.
void wsmod_job_log_start(const bool counts, const bool check) {
    g_counts = counts;
    g_check = check;
    const HANDLE logger = CreateThread(nullptr, 0, log_loop, nullptr, 0, nullptr);
    if (logger == nullptr) {
        wsmod_log("texture_jobs: no thread for the debug logging (error %lu)", GetLastError());
        return;
    }
    CloseHandle(logger);
}
