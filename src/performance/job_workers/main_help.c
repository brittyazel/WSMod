// main_help.c - the main thread runs the job it waits for (see main_help.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "main_help.h"

#include "../../platform/clock.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdint.h>
#include <string.h>

/// The game's functions this uses (build 16042), each checked by its first bytes.
static constexpr uint32_t JOB_WAIT_RVA = 0x1c6420; ///< FUN_1401c6420(job, budget): waits for a job
static constexpr uint8_t JOB_WAIT_BYTES[] = {
        0x40, 0x55, 0x56, 0x41, 0x56, 0x48, 0x83, 0xec, 0x70, 0x83, 0x79, 0x28, 0x04, 0x48, 0x8b, 0xea,
    };
static constexpr uint32_t PRIORITY_RVA = 0x1c6050; ///< FUN_1401c6050(job, priority): raises a job and its parts
static constexpr uint8_t PRIORITY_BYTES[] = {
        0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x8b, 0xfa, 0x48, 0x8b, 0xf1, 0x39,
    };
static constexpr uint32_t PICK_RVA = 0x1d76e0; ///< FUN_1401d76e0(queues): the job to take an instance of, or null
static constexpr uint8_t PICK_BYTES[] = {
        0x48, 0x83, 0xec, 0x28, 0x48, 0x83, 0x79, 0x30, 0x00, 0x4c, 0x8b, 0xd1, 0x75, 0x53, 0xb8, 0x03,
    };
static constexpr uint32_t DEQUEUE_RVA = 0x1d7680; ///< FUN_1401d7680(queues, job): takes a job off its queue
static constexpr uint8_t DEQUEUE_BYTES[] = {
        0x4c, 0x8b, 0x82, 0x88, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x82, 0x90, 0x00, 0x00, 0x00, 0x4c, 0x8b,
    };
static constexpr uint32_t RUN_RVA = 0x1c89c0; ///< FUN_1401c89c0(_, record, job, instance): runs and reports one
static constexpr uint8_t RUN_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x57,
    };
static constexpr uint32_t LOCK_RVA = 0x3d8f0; ///< FUN_14003d8f0(holder, lock): takes the game's re-entrant lock
static constexpr uint8_t LOCK_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9,
    };
static constexpr uint32_t UNLOCK_RVA = 0x3d880; ///< FUN_14003d880(holder): releases it
static constexpr uint8_t UNLOCK_BYTES[] = {
        0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x19, 0x48, 0x8b, 0x43, 0x08, 0x48, 0x83, 0xf8,
    };
/// The semaphore's methods (C_140b5e750's vtable slots 2 and 3), checked against the object's own vtable.
static constexpr uint32_t SEMAPHORE_RELEASE_RVA = 0x1a03d0; ///< FUN_1401a03d0(semaphore, count)
static constexpr uint32_t SEMAPHORE_WAIT_RVA = 0x1a03f0; ///< FUN_1401a03f0(semaphore, timeout_ms): true if taken

/// PTR_140c63758: the job system.
static constexpr uint32_t JOB_SYSTEM_POINTER_RVA = 0xc63758;
// the job system's fields
static constexpr size_t SYSTEM_TLS_SLOT = 0x04; ///< DWORD: the thread-local slot of each thread's record
static constexpr size_t SYSTEM_LOCK = 0x08; ///< its one lock
static constexpr size_t SYSTEM_QUEUES = 0x78; ///< the run queues (FUN_1401d76e0's argument)
static constexpr size_t SYSTEM_CURRENT = 0xa8; ///< the job whose instances are being taken (the queues' +0x30)
static constexpr size_t SYSTEM_SEMAPHORE = 0xb0; ///< one token for each job instance queued
// a job's fields
static constexpr size_t JOB_INSTANCES = 0x10; ///< uint32: how many instances it runs as
static constexpr size_t JOB_STATE = 0x28; ///< int: 2 queued, 3 running, 4 done
static constexpr size_t JOB_TAKEN = 0x9c; ///< uint32: instances taken so far
static constexpr int STATE_QUEUED = 2;
static constexpr int STATE_DONE = 4;
/// The priority the game's job wait gives the awaited job on a thread that is not a worker.
static constexpr int MAIN_PRIORITY = 2;
/// How deep the main thread may help: a job it runs may itself wait for another.
static constexpr int MAX_DEPTH = 4;
/// How often the off switch is looked for, and the counts logged, in milliseconds.
static constexpr uint64_t SWITCH_INTERVAL_MS = 1000;
static constexpr uint64_t LOG_INTERVAL_MS = 10000;

/// FUN_1401c6420: waits for `job` within `budget` (a game budget; its milliseconds negative: no limit).
///
/// @param job     The job.
/// @param budget  The budget.
/// @return Nonzero when the job is done.
typedef uint64_t JobWait(uint8_t* job, uint32_t* budget);
/// FUN_1401c6050: raises a job's priority, and its parts'.
///
/// @param job       The job.
/// @param priority  The priority.
typedef void JobPrioritize(uint8_t* job, int priority);
/// FUN_1401d76e0: the job whose next instance is to be taken (made current, and running, when it is first picked).
///
/// @param queues  The job system's run queues.
/// @return The job, or nullptr when none is queued.
typedef uint8_t* JobPick(uint8_t* queues);
/// FUN_1401d7680: takes a job off its run queue.
///
/// @param queues  The run queues.
/// @param job     The job.
typedef void JobDequeue(uint8_t* queues, uint8_t* job);
/// FUN_1401c89c0: runs one instance of a job on the calling thread, as `record`'s thread, and reports it.
///
/// @param unused    Overwritten before it is read.
/// @param record    The thread's record in the job system.
/// @param job       The job.
/// @param instance  The instance.
typedef void JobRun(uint32_t unused, void* record, uint8_t* job, uint32_t instance);
/// FUN_14003d8f0: takes the game's re-entrant lock, noting it in `holder`.
///
/// @param holder  Receives what releasing needs.
/// @param lock    The lock.
/// @return What the game's function returns (unused).
typedef void* GameLock(void** holder, void* lock);
/// FUN_14003d880: releases the lock noted in `holder`.
///
/// @param holder  What GameLock noted.
typedef void GameUnlock(void** holder);
/// FUN_1401a03f0: waits for a token of the semaphore.
///
/// @param semaphore   The semaphore object.
/// @param timeout_ms  How long; 0 only looks.
/// @return True if a token was taken.
typedef bool SemaphoreWait(void* semaphore, uint32_t timeout_ms);
/// FUN_1401a03d0: gives tokens back to the semaphore.
///
/// @param semaphore  The semaphore object.
/// @param count      How many.
typedef void SemaphoreRelease(void* semaphore, int count);

static JobWait job_wait_detour;

static JobWait* g_real_wait;
static JobPrioritize* g_prioritize;
static JobPick* g_pick;
static JobDequeue* g_dequeue;
static JobRun* g_run;
static GameLock* g_lock;
static GameUnlock* g_unlock;
static uint8_t* const* g_system;
static uintptr_t g_semaphore_wait;
static uintptr_t g_semaphore_release;

// the main thread's, and only it reads or writes them
static DWORD g_main_thread;
static int g_depth;
static bool g_log_counts;
static WSModFileSwitch g_off_switch;
static uint64_t g_next_switch_ms;
static uint64_t g_next_log_ms;
static uint64_t g_waits_helped; ///< waits on a queued job the main thread ran instances in
static uint64_t g_instances; ///< instances it ran
static uint64_t g_instances_awaited; ///< of them, the awaited job's own
static int64_t g_run_ticks; ///< their time

/// Reads a field of the game's.
///
/// @param at  Where it is.
/// @return Its value.
static uint32_t u32_at(const uint8_t* at) {
    uint32_t value;
    memcpy(&value, at, sizeof value);
    return value;
}

/// Reads a pointer field of the game's.
///
/// @param at  Where it is.
/// @return Its value.
static uint8_t* pointer_at(const uint8_t* at) {
    uint8_t* value;
    memcpy(&value, at, sizeof value);
    return value;
}

/// The state of a job (+0x28).
///
/// @param job  The job.
/// @return Its state.
static int job_state(const uint8_t* job) {
    int state;
    memcpy(&state, job + JOB_STATE, sizeof state);
    return state;
}

/// Takes the next job instance as the game's helping wait does: a token first, without waiting, then under the lock
/// the job FUN_1401d76e0 gives, its instance counted (and the job taken off the queues with its last), and the token
/// given back if there was nothing to take.
///
/// @param system     The job system.
/// @param semaphore  Its semaphore.
/// @param instance   Receives the instance taken.
/// @return The job, or nullptr when there is no instance to take.
static uint8_t* take_instance(uint8_t* system, void* semaphore, uint32_t* instance) {
    if (!((SemaphoreWait*)g_semaphore_wait)(semaphore, 0)) {
        return nullptr; // every instance queued has been taken
    }
    void* holder = nullptr;
    g_lock(&holder, system + SYSTEM_LOCK);
    uint8_t* job = g_pick(system + SYSTEM_QUEUES);
    if (job) {
        const uint32_t taken = u32_at(job + JOB_TAKEN);
        const uint32_t now = taken + 1;
        memcpy(job + JOB_TAKEN, &now, sizeof now);
        if (now == u32_at(job + JOB_INSTANCES)) {
            if (job == pointer_at(system + SYSTEM_CURRENT)) {
                uint8_t* const none = nullptr;
                memcpy(system + SYSTEM_CURRENT, &none, sizeof none);
            }
            else {
                g_dequeue(system + SYSTEM_QUEUES, job);
            }
        }
        *instance = taken;
    }
    g_unlock(&holder);
    if (!job) {
        ((SemaphoreRelease*)g_semaphore_release)(semaphore, 1); // a token meant for a worker: given back
    }
    return job;
}

/// The main thread's help with a wait on `job`, still queued: raises its priority as the game's wait does, then runs
/// job instances (the awaited job's first, as it is now the highest) until it is done or nothing is left to take.
///
/// @param job  The awaited job.
static void help(uint8_t* job) {
    uint8_t* system = *g_system;
    if (!system) {
        return;
    }
    DWORD slot;
    memcpy(&slot, system + SYSTEM_TLS_SLOT, sizeof slot);
    void* record = TlsGetValue(slot);
    void* semaphore = pointer_at(system + SYSTEM_SEMAPHORE);
    if (!record || !semaphore) {
        return;
    }
    // the semaphore's own methods, as long as they are the ones this knows
    void* const* vtable = *(void* const* const*)semaphore;
    if ((uintptr_t)vtable[3] != g_semaphore_wait || (uintptr_t)vtable[2] != g_semaphore_release) {
        return;
    }
    void* holder = nullptr;
    g_lock(&holder, system + SYSTEM_LOCK);
    g_prioritize(job, MAIN_PRIORITY);
    g_unlock(&holder);
    bool helped = false;
    while (job_state(job) != STATE_DONE) {
        uint32_t instance = 0;
        uint8_t* taken = take_instance(system, semaphore, &instance);
        if (!taken) {
            break;
        }
        helped = true;
        const int64_t start = g_log_counts ? wsmod_clock_ticks() : 0;
        g_run(0, record, taken, instance);
        if (g_log_counts) {
            g_run_ticks += wsmod_clock_ticks() - start;
            g_instances++;
            g_instances_awaited += taken == job;
        }
    }
    g_waits_helped += helped;
}

/// Logs the counts since the last log (debug_log_levels), and starts them again.
///
/// @param now  GetTickCount64.
static void log_counts(const uint64_t now) {
    if (now < g_next_log_ms) {
        return;
    }
    g_next_log_ms = now + LOG_INTERVAL_MS;
    wsmod_log("job_workers: in 10 s, the main thread helped in %llu job waits: ran %llu job instances (%llu of the "
              "awaited jobs), %.1f ms%s", (unsigned long long)g_waits_helped, (unsigned long long)g_instances,
              (unsigned long long)g_instances_awaited, wsmod_clock_ms(g_run_ticks),
              g_off_switch.on ? "; OFF (wsmod\\main_helps_off)" : "");
    g_waits_helped = 0;
    g_instances = 0;
    g_instances_awaited = 0;
    g_run_ticks = 0;
}

/// Replacement for the job wait FUN_1401c6420 (see JobWait): on the main thread, for a wait with no time limit on a
/// job still queued, helps first (help); then the game's wait.
///
/// @param job     The job.
/// @param budget  The game budget.
/// @return What the game's wait returns.
static uint64_t job_wait_detour(uint8_t* job, uint32_t* budget) {
    if (GetCurrentThreadId() != g_main_thread) {
        return g_real_wait(job, budget);
    }
    const uint64_t now = GetTickCount64();
    if (now >= g_next_switch_ms) {
        g_next_switch_ms = now + SWITCH_INTERVAL_MS;
        if (wsmod_file_switch_changed(&g_off_switch, now)) {
            wsmod_log("job_workers: %s", g_off_switch.on
                                             ? "the main thread waits for its jobs as before (wsmod\\main_helps_off)"
                                             : "the main thread runs the jobs it waits for again");
        }
    }
    if (g_log_counts) {
        log_counts(now);
    }
    int32_t milliseconds;
    if (budget) {
        memcpy(&milliseconds, budget, sizeof milliseconds);
    }
    if (!g_off_switch.on && budget && milliseconds < 0 && g_depth < MAX_DEPTH && job_state(job) == STATE_QUEUED) {
        g_depth++;
        help(job);
        g_depth--;
    }
    return g_real_wait(job, budget);
}

/// Checks the bytes of every function used, finds them and the job system, notes the main thread and hooks the wait.
bool wsmod_main_help_install(const bool log_counts) {
    if (!wsmod_game_image_matches(JOB_WAIT_RVA, JOB_WAIT_BYTES, sizeof JOB_WAIT_BYTES) ||
        !wsmod_game_image_matches(PRIORITY_RVA, PRIORITY_BYTES, sizeof PRIORITY_BYTES) ||
        !wsmod_game_image_matches(PICK_RVA, PICK_BYTES, sizeof PICK_BYTES) ||
        !wsmod_game_image_matches(DEQUEUE_RVA, DEQUEUE_BYTES, sizeof DEQUEUE_BYTES) ||
        !wsmod_game_image_matches(RUN_RVA, RUN_BYTES, sizeof RUN_BYTES) ||
        !wsmod_game_image_matches(LOCK_RVA, LOCK_BYTES, sizeof LOCK_BYTES) ||
        !wsmod_game_image_matches(UNLOCK_RVA, UNLOCK_BYTES, sizeof UNLOCK_BYTES)) {
        wsmod_log("job_workers: the job wait's code is not the build this knows; the main thread waits as before");
        return false;
    }
    g_prioritize = wsmod_game_image_rva_to_ptr(PRIORITY_RVA, 1);
    g_pick = wsmod_game_image_rva_to_ptr(PICK_RVA, 1);
    g_dequeue = wsmod_game_image_rva_to_ptr(DEQUEUE_RVA, 1);
    g_run = wsmod_game_image_rva_to_ptr(RUN_RVA, 1);
    g_lock = wsmod_game_image_rva_to_ptr(LOCK_RVA, 1);
    g_unlock = wsmod_game_image_rva_to_ptr(UNLOCK_RVA, 1);
    g_system = wsmod_game_image_rva_to_ptr(JOB_SYSTEM_POINTER_RVA, sizeof(void*));
    g_semaphore_wait = (uintptr_t)wsmod_game_image_rva_to_ptr(SEMAPHORE_WAIT_RVA, 1);
    g_semaphore_release = (uintptr_t)wsmod_game_image_rva_to_ptr(SEMAPHORE_RELEASE_RVA, 1);
    if (!g_system || !g_semaphore_wait || !g_semaphore_release) {
        wsmod_log("job_workers: the job system is not in the game's image; the main thread waits as before");
        return false;
    }
    g_main_thread = GetCurrentThreadId();
    g_log_counts = log_counts;
    g_next_log_ms = GetTickCount64() + LOG_INTERVAL_MS;
    if (!wsmod_file_switch_init(&g_off_switch, "wsmod\\main_helps_off", SWITCH_INTERVAL_MS)) {
        wsmod_log("job_workers: no off switch for the main thread's help (the path could not be made)");
    }
    if (!wsmod_hook_install(JOB_WAIT_RVA, (void*)job_wait_detour, (void**)&g_real_wait)) {
        wsmod_log("job_workers: the job wait could not be hooked; the main thread waits as before");
        return false;
    }
    wsmod_log("job_workers: the main thread runs a queued job it waits for (and others queued) instead of sleeping");
    return true;
}
