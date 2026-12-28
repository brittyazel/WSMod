// job_pool.c - the light jobs' threads and their host (see job_pool.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "job_pool.h"

#include "light_job.h"

#include "../../platform/game/image.h"
#include "../../platform/game/job_layout.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// FUN_14001c520, the game's budget helper (build 16042).
static constexpr uint32_t BUDGET_LEFT_RVA = 0x01c520;
#define BUDGET_LEFT_START "40 53 48 83 EC 20 83 39 00 48 8B D9 7D 09 83 C8 FF"

/// A thread's record in the job system's thread-local slot, as the game's workers keep it.
typedef struct {
    uint32_t helps; ///< 0x00 1 = a worker that helps run jobs while it waits (never, here)
    uint32_t running; ///< 0x04 the worker loop's own flag
    void* current_job; ///< 0x08 the job whose work is running (the texture work reads its +0x60)
} ThreadRecord;

/// The game's budget helper (FUN_14001c520): how long a wait with a game budget (milliseconds at +0, the start's
/// performance-counter time at +8) may still last. It marks a used-up budget used up (0 at +0).
///
/// @param budget  The budget.
/// @return -1 for no limit, 0 when used up, else the milliseconds left.
typedef int32_t BudgetLeft(void* budget);

/// WaitOnAddress, looked up at start-up.
typedef BOOL WINAPI WaitOnAddressFunction(volatile void* address, void* compare, SIZE_T size, DWORD timeout_ms);

/// WakeByAddressAll, looked up at start-up.
typedef void WINAPI WakeByAddressAllFunction(void* address);

static BudgetLeft* g_budget_left;
static WaitOnAddressFunction* g_wait_on_address;
static WakeByAddressAllFunction* g_wake_by_address_all;
static uint8_t* const* g_job_system;

/// Whether the calling thread is one of the pool's.
static _Thread_local bool t_pool_thread;

// the queue of function jobs ready to run
static SRWLOCK g_queue_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE g_queue_ready = CONDITION_VARIABLE_INIT;
static WSModLightJob* g_queue_first;
static WSModLightJob* g_queue_last;

/// Freed light jobs' blocks, kept for the next jobs (a lock-free list; HeapAlloc's blocks are 16-byte aligned, as its
/// entries must be).
static SLIST_HEADER g_free_jobs;
/// How many freed blocks are kept at most (~1 MB).
static constexpr USHORT FREE_JOBS_KEPT = 4096;
static_assert(sizeof(WSModLightJob) >= sizeof(SLIST_ENTRY), "a freed job's block holds the list's link");

static atomic_uint g_unexpected_slots; ///< bit n: slot n was called (logged once)

// ---- what light jobs need ---------------------------------------------------------------------------------------

/// Allocates zeroed memory for a light job: a freed job's block if one is kept, else from the process heap (whose
/// lock every heap call takes; a burst of loads makes and frees thousands of jobs a second).
///
/// @param size  Bytes (always sizeof(WSModLightJob)).
/// @return The memory, or nullptr.
static void* host_allocate(const size_t size) {
    if (size == sizeof(WSModLightJob)) {
        void* block = InterlockedPopEntrySList(&g_free_jobs);
        if (block != nullptr) {
            memset(block, 0, size);
            return block;
        }
    }
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
}

/// Keeps a freed job's block for the next job (up to FREE_JOBS_KEPT of them), or gives it back to the heap.
///
/// @param memory  What host_allocate gave.
static void host_free(void* memory) {
    if (QueryDepthSList(&g_free_jobs) < FREE_JOBS_KEPT) {
        InterlockedPushEntrySList(&g_free_jobs, memory);
        return;
    }
    HeapFree(GetProcessHeap(), 0, memory);
}

/// Queues a function job for the pool.
///
/// @param job  The job.
static void host_schedule(WSModLightJob* job) {
    job->next_queued = nullptr;
    AcquireSRWLockExclusive(&g_queue_lock);
    if (g_queue_last != nullptr) {
        g_queue_last->next_queued = job;
    }
    else {
        g_queue_first = job;
    }
    g_queue_last = job;
    ReleaseSRWLockExclusive(&g_queue_lock);
    WakeConditionVariable(&g_queue_ready);
}

/// Calls a function job's work as the game's worker would (FUN_1401c89c0, call type 2): with the job as the thread's
/// current job in the job system's thread-local record.
///
/// @param job  The job.
/// @return The work's hr.
static uint32_t host_call(WSModLightJob* job) {
    const DWORD slot = *(const DWORD*)(*g_job_system + WSMOD_JOB_SYSTEM_TLS_SLOT);
    ThreadRecord record = {.helps = 0, .running = 0, .current_job = job};
    void* previous = TlsGetValue(slot);
    TlsSetValue(slot, &record);
    const uint32_t hr = job->function(job->context);
    TlsSetValue(slot, previous);
    return hr;
}

/// Sleeps on a light job's state word.
///
/// @param address     The word.
/// @param seen        Its value when the caller looked.
/// @param timeout_ms  The longest sleep; -1 for no limit.
static void host_wait(_Atomic uint32_t* address, uint32_t seen, const int32_t timeout_ms) {
    (void)g_wait_on_address(address, &seen, sizeof seen, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms);
}

/// Wakes every thread sleeping on a light job's state word.
///
/// @param address  The word.
static void host_wake(_Atomic uint32_t* address) {
    g_wake_by_address_all((void*)address);
}

/// The calling thread's id.
///
/// @return It.
static uint32_t host_thread_id() {
    return GetCurrentThreadId();
}

/// The time left of a game wait budget, by the game's own helper.
///
/// @param budget  The budget.
/// @return -1 for no limit, 0 when used up, else milliseconds.
static int32_t host_remaining_ms(void* budget) {
    return g_budget_left(budget);
}

/// Logs, once per slot, that the game called a light job's slot it was not expected to.
///
/// @param slot    The slot (-1: a pool job's result could not be reported).
/// @param caller  The caller's address.
static void host_unexpected(const int slot, void* caller) {
    const uint32_t bit = slot >= 0 && slot < 31 ? 1u << slot : 1u << 31;
    if ((atomic_fetch_or(&g_unexpected_slots, bit) & bit) != 0) {
        return;
    }
    if (wsmod_game_image_contains(caller)) {
        wsmod_log("texture_jobs: UNEXPECTED: slot %d of a light job called from rva 0x%x", slot,
                  wsmod_game_image_rva_of(caller));
    }
    else {
        wsmod_log("texture_jobs: UNEXPECTED: slot %d of a light job called from outside the game's code", slot);
    }
}

/// The clock debug_check keeps the jobs' ages by.
///
/// @return Milliseconds.
static uint64_t host_now_ms() {
    return GetTickCount64();
}

static WSModLightJobHost g_host = {
        .allocate = host_allocate,
        .free = host_free,
        .schedule = host_schedule,
        .call = host_call,
        .wait = host_wait,
        .wake = host_wake,
        .thread_id = host_thread_id,
        .remaining_ms = host_remaining_ms,
        .unexpected = host_unexpected,
        .now_ms = nullptr,
    };

// ---- the threads --------------------------------------------------------------------------------------------------

/// A pool thread: takes the next ready job and runs it, for ever.
///
/// @param unused  Nothing.
/// @return Nothing: it runs until the game exits.
static DWORD WINAPI pool_loop(void* unused) {
    (void)unused;
    t_pool_thread = true;
    for (;;) {
        AcquireSRWLockExclusive(&g_queue_lock);
        while (g_queue_first == nullptr) {
            SleepConditionVariableSRW(&g_queue_ready, &g_queue_lock, INFINITE, 0);
        }
        WSModLightJob* job = g_queue_first;
        g_queue_first = job->next_queued;
        if (g_queue_first == nullptr) {
            g_queue_last = nullptr;
        }
        ReleaseSRWLockExclusive(&g_queue_lock);
        job->next_queued = nullptr;
        wsmod_light_job_run(job);
    }
    return 0;
}

/// Looks up WaitOnAddress and WakeByAddressAll (Windows 8 and later; Wine has them).
///
/// @return False if either is missing.
static bool find_address_waits() {
    static const wchar_t* const MODULES[] = {L"kernelbase.dll", L"api-ms-win-core-synch-l1-2-0.dll"};
    for (size_t index = 0; index < sizeof MODULES / sizeof MODULES[0]; index++) {
        HMODULE module = GetModuleHandleW(MODULES[index]);
        if (module == nullptr) {
            module = LoadLibraryW(MODULES[index]);
        }
        if (module == nullptr) {
            continue;
        }
        g_wait_on_address = (WaitOnAddressFunction*)(void*)GetProcAddress(module, "WaitOnAddress");
        g_wake_by_address_all = (WakeByAddressAllFunction*)(void*)GetProcAddress(module, "WakeByAddressAll");
        if (g_wait_on_address != nullptr && g_wake_by_address_all != nullptr) {
            return true;
        }
    }
    return false;
}

/// Checks the budget helper's bytes and finds it, the job system and the two waiting functions.
bool wsmod_job_pool_find() {
    if (!wsmod_game_image_matches_pattern(BUDGET_LEFT_RVA, BUDGET_LEFT_START)) {
        wsmod_log("texture_jobs: the game's job code is not the build this knows, nothing changed");
        return false;
    }
    if (!find_address_waits()) {
        wsmod_log("texture_jobs: WaitOnAddress is missing (Windows 7?), nothing changed");
        return false;
    }
    g_job_system = wsmod_game_image_rva_to_ptr(WSMOD_JOB_SYSTEM_POINTER_RVA, sizeof(void*));
    g_budget_left = wsmod_game_image_rva_to_ptr(BUDGET_LEFT_RVA, 1);
    if (g_job_system == nullptr || g_budget_left == nullptr) {
        wsmod_log("texture_jobs: the job system is not in the game's image, nothing changed");
        return false;
    }
    return true;
}

/// Gives light_job its host, then starts as many of the threads as can be.
uint32_t wsmod_job_pool_start(const uint32_t threads, const bool track_ages) {
    if (track_ages) {
        g_host.now_ms = host_now_ms;
    }
    InitializeSListHead(&g_free_jobs);
    wsmod_light_jobs_init(&g_host);
    uint32_t started = 0;
    for (uint32_t index = 0; index < threads; index++) {
        const HANDLE thread = CreateThread(nullptr, 0, pool_loop, nullptr, 0, nullptr);
        if (thread != nullptr) {
            CloseHandle(thread);
            started++;
        }
    }
    if (started == 0) {
        wsmod_log("texture_jobs: no thread could be started (error %lu), nothing changed", GetLastError());
    }
    return started;
}

/// Reads the thread's mark.
bool wsmod_job_pool_is_thread() {
    return t_pool_thread;
}
