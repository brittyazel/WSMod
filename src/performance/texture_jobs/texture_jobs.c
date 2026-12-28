// texture_jobs.c - the texture loader's jobs on WSMod's own threads (see texture_jobs.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "texture_jobs.h"

#include "job_choice.h"
#include "light_job.h"
#include "options.h"

#include "../../core/job_system.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/game/job_layout.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/process.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// RVAs from the decompilation of build 16042, each with the bytes expected there
static constexpr uint32_t MAKE_FUNCTION_JOB_RVA = 0x19dca0;
#define MAKE_FUNCTION_JOB_START "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 41 56 41 57"
static constexpr uint32_t MAKE_OBJECT_JOB_RVA = 0x19e010;
#define MAKE_OBJECT_JOB_START "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 48 8B EC"
static constexpr uint32_t REPORT_RESULT_RVA = 0x19e200;
#define REPORT_RESULT_START "48 89 5C 24 18 55 56 41 56 48 8B EC 48 81 EC 10 01 00 00"
static constexpr uint32_t LOADER_READ_HEADER_RVA = 0x2aee80;
#define LOADER_READ_HEADER_START "48 89 5C 24 18 48 89 74 24 20 57 48 83 EC 60 45 33 C0"
static constexpr uint32_t BUDGET_LEFT_RVA = 0x01c520;
#define BUDGET_LEFT_START "40 53 48 83 EC 20 83 39 00 48 8B D9 7D 09 83 C8 FF"

static constexpr uint32_t HEADER_JOB_RVA = 0x2af030; ///< FUN_1402af030, the header job's work
static constexpr uint32_t DECODE_JOB_RVA = 0x2affc0; ///< FUN_1402affc0, the decode job's work
static constexpr uint32_t MAKE_TEXTURE_WORK_VTABLE_RVA = 0xb61fd8; ///< C_140b61fd8: a texture's making
static constexpr uint32_t FILE_READ_WORK_VTABLE_RVA = 0xb5ff20; ///< C_140b5ff20: a stream's read
static constexpr uint32_t CALL_TYPE_CONTEXT = 2; ///< the game's call type: hr = function(context)
static constexpr uint64_t FAILED = 0x80004005; ///< E_FAIL, what a failed schedule returns

/// How old a job must be for debug_check to report it.
static constexpr uint64_t OLD_JOB_MS = 10000;

/// What the game hands its function-job maker (FUN_14019dca0's first argument).
typedef struct {
    uint32_t flags; ///< 0x00 the job's kind flags
    uint32_t call_type; ///< 0x04
    void* context; ///< 0x08
    void* function; ///< 0x10
    void* argument; ///< 0x18
    uint32_t result_count; ///< 0x20
} JobDescription;

static_assert(offsetof(JobDescription, function) == 0x10 && offsetof(JobDescription, result_count) == 0x20,
              "the game's job description");

/// A thread's record in the job system's thread-local slot, as the game's workers keep it.
typedef struct {
    uint32_t helps; ///< 0x00 1 = a worker that helps run jobs while it waits (never, here)
    uint32_t running; ///< 0x04 the worker loop's own flag
    void* current_job; ///< 0x08 the job whose work is running (the texture work reads its +0x60)
} ThreadRecord;

/// The game's function-job maker (FUN_14019dca0).
///
/// @param description  What to run.
/// @param options      Bit 0: do not start it.
/// @param dependency   The job it runs after, or nullptr.
/// @param out          Receives the job (with a reference), or nullptr to let it go once started.
/// @return 0, or a failing HRESULT.
typedef uint64_t MakeFunctionJob(const JobDescription* description, uint64_t options, void* dependency, void** out);

/// The game's object-job maker (FUN_14019e010).
///
/// @param unused1     Not read.
/// @param work        The work object.
/// @param unused3     Not read.
/// @param dependency  The job it starts after, or nullptr.
/// @param out         Receives the job (with a reference), or nullptr.
/// @return 0, or a failing HRESULT.
typedef uint64_t MakeObjectJob(void* unused1, void* work, void* unused3, void* dependency, void** out);

/// The game's "a job's result is in" (FUN_14019e200).
///
/// @param job    The job.
/// @param hr     The result.
/// @param index  Which result (the low 32 bits).
typedef void ReportResult(void* job, uint32_t hr, uint64_t index);

/// The texture loader's header read (FUN_1402aee80, slot 3 of C_140b62010).
///
/// @param loader  The loader.
/// @return 0, or a failing HRESULT.
typedef uint32_t LoaderReadHeader(void* loader);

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

static MakeFunctionJob make_function_detour;
static MakeObjectJob make_object_detour;
static ReportResult report_detour;
static LoaderReadHeader loader_read_header_detour;

static MakeFunctionJob* g_real_make_function;
static MakeObjectJob* g_real_make_object;
static ReportResult* g_real_report;
static LoaderReadHeader* g_real_loader_read_header;
static BudgetLeft* g_budget_left;
static WaitOnAddressFunction* g_wait_on_address;
static WakeByAddressAllFunction* g_wake_by_address_all;

static uintptr_t g_header_job;
static uintptr_t g_decode_job;
static uintptr_t g_make_texture_vtable;
static uintptr_t g_file_read_vtable;
static uint8_t* const* g_job_system;

/// Whether the calling thread is in the texture loader's header read or running a light job's work.
static _Thread_local uint32_t t_in_loader;

// the pool: a queue of function jobs ready to run
static SRWLOCK g_queue_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE g_queue_ready = CONDITION_VARIABLE_INIT;
static WSModLightJob* g_queue_first;
static WSModLightJob* g_queue_last;

static WSModTextureJobsOptions g_options;

/// While this file is there, no load begins on light jobs. Only its own thread looks (watch_loop).
#define OFF_SWITCH_PATH "wsmod\\texture_jobs_off"
static WSModFileSwitch g_off_switch;
static atomic_bool g_off;

/// Freed light jobs' blocks, kept for the next jobs (a lock-free list; HeapAlloc's blocks are 16-byte aligned, as its
/// entries must be).
static SLIST_HEADER g_free_jobs;
/// How many freed blocks are kept at most (~1 MB).
static constexpr USHORT FREE_JOBS_KEPT = 4096;
static_assert(sizeof(WSModLightJob) >= sizeof(SLIST_ENTRY), "a freed job's block holds the list's link");

// debug_log_counts' counts since the last log
static atomic_uint g_made_header, g_made_decode, g_made_read, g_made_texture;
static atomic_uint g_refused; ///< jobs that would have depended on a light job but could not be light
static atomic_uint g_bad_reports; ///< a light job's result reported out of range or twice
static atomic_uint g_unexpected_slots; ///< bit n: slot n was called (logged once)

// ---- what light jobs need from the game's side ------------------------------------------------------------------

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
/// current job in the job system's thread-local record, and the thread marked as in the texture loader (the header
/// job makes the data's read).
///
/// @param job  The job.
/// @return The work's hr.
static uint32_t host_call(WSModLightJob* job) {
    const DWORD slot = *(const DWORD*)(*g_job_system + WSMOD_JOB_SYSTEM_TLS_SLOT);
    ThreadRecord record = {.helps = 0, .running = 0, .current_job = job};
    void* previous = TlsGetValue(slot);
    TlsSetValue(slot, &record);
    t_in_loader++;
    const uint32_t hr = job->function(job->context);
    t_in_loader--;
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

// ---- the pool -----------------------------------------------------------------------------------------------------

/// A pool thread: takes the next ready job and runs it, for ever.
///
/// @param unused  Nothing.
/// @return Nothing: it runs until the game exits.
static DWORD WINAPI pool_loop(void* unused) {
    (void)unused;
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

// ---- the hooks ----------------------------------------------------------------------------------------------------

/// Counts a job that would have depended on a light job but could not be made light, and logs the first of each 10
/// seconds' count (debug_log_counts takes the count back to 0); the caller then fails it like a failed schedule.
///
/// @param what  Which maker, for the log.
static void refuse(const char* what) {
    if (atomic_fetch_add(&g_refused, 1) == 0) {
        wsmod_log("texture_jobs: a %s job depending on a light job could not be light; failed like a schedule", what);
    }
}

/// Whether the off switch is on.
///
/// @return It.
static bool jobs_off() {
    return atomic_load_explicit(&g_off, memory_order_relaxed);
}

/// What a job the game asks for is to depend on.
///
/// @param dependency  The job it runs after, or nullptr.
/// @return Which kind that is.
static WSModJobDependency depends_on(const void* dependency) {
    if (dependency == nullptr) {
        return WSMOD_DEPENDS_ON_NOTHING;
    }
    return wsmod_light_job_is(dependency) ? WSMOD_DEPENDS_ON_LIGHT : WSMOD_DEPENDS_ON_GAMES;
}

/// Replacement for the function-job maker: the header and decode jobs, when what they depend on is light, become
/// light jobs; any other job that would depend on a light job fails; everything else is the game's.
///
/// @param description  Passed through.
/// @param options      Passed through.
/// @param dependency   Passed through.
/// @param out          Passed through.
/// @return 0, or a failing HRESULT.
static uint64_t make_function_detour(const JobDescription* description, const uint64_t options, void* dependency,
                                     void** out) {
    const WSModJobDependency depends = depends_on(dependency);
    if (depends != WSMOD_DEPENDS_ON_LIGHT) {
        // no function job begins a load: a header or decode job always runs after a read
        return g_real_make_function(description, options, dependency, out);
    }
    const uintptr_t function = (uintptr_t)description->function;
    const bool known = (function == g_header_job || function == g_decode_job) &&
        description->call_type == CALL_TYPE_CONTEXT && description->result_count == 1 && options == 0 && out != nullptr;
    if (wsmod_job_choice(depends, known, jobs_off()) == WSMOD_JOB_LIGHT) {
        WSModLightJob* job = wsmod_light_job_function(description->flags,
                                                      (WSModLightJobFunction*)description->function,
                                                      description->context, description->argument, dependency);
        if (job != nullptr) {
            *out = job;
            wsmod_light_job_start(job);
            if (g_options.debug_log_counts) {
                atomic_fetch_add(function == g_header_job ? &g_made_header : &g_made_decode, 1);
            }
            return 0;
        }
    }
    refuse("function");
    return FAILED;
}

/// Replacement for the object-job maker: a texture's making, and a file read made in the texture loader, become light
/// jobs when what they depend on is light, or when that is nothing and the off switch is not on; any other job that
/// would depend on a light job fails; everything else is the game's.
///
/// @param unused1     Passed through.
/// @param work        Passed through.
/// @param unused3     Passed through.
/// @param dependency  Passed through.
/// @param out         Passed through.
/// @return 0, or a failing HRESULT.
static uint64_t make_object_detour(void* unused1, void* work, void* unused3, void* dependency, void** out) {
    const WSModJobDependency depends = depends_on(dependency);
    bool making = false;
    bool reading = false;
    if (work != nullptr && out != nullptr && depends != WSMOD_DEPENDS_ON_GAMES) {
        const uintptr_t vtable = *(const uintptr_t*)work;
        making = vtable == g_make_texture_vtable;
        reading = vtable == g_file_read_vtable && t_in_loader != 0;
    }
    if (wsmod_job_choice(depends, making || reading, jobs_off()) == WSMOD_JOB_LIGHT) {
        WSModLightJob* job = wsmod_light_job_object(work, dependency);
        if (job != nullptr) {
            *out = job;
            wsmod_light_job_start(job);
            if (g_options.debug_log_counts) {
                atomic_fetch_add(making ? &g_made_texture : &g_made_read, 1);
            }
            return 0;
        }
    }
    if (depends == WSMOD_DEPENDS_ON_LIGHT) {
        refuse("object");
        return FAILED;
    }
    return g_real_make_object(unused1, work, unused3, dependency, out);
}

/// Replacement for "a job's result is in": a light job's result goes to it, any other job's to the game.
///
/// @param job    Passed through.
/// @param hr     Passed through.
/// @param index  Passed through.
static void report_detour(void* job, const uint32_t hr, const uint64_t index) {
    if (!wsmod_light_job_is(job)) {
        g_real_report(job, hr, index);
        return;
    }
    if (!wsmod_light_job_report(job, hr, (uint32_t)index) && atomic_fetch_add(&g_bad_reports, 1) == 0) {
        wsmod_log("texture_jobs: a light job's result was reported twice or out of range (index %u)",
                  (unsigned)(uint32_t)index);
    }
}

/// Replacement for the texture loader's header read: marks the thread as in the texture loader while it runs, so the
/// read it makes becomes a light job.
///
/// @param loader  Passed through.
/// @return What the game's header read returned.
static uint32_t loader_read_header_detour(void* loader) {
    t_in_loader++;
    const uint32_t result = g_real_loader_read_header(loader);
    t_in_loader--;
    return result;
}

// ---- debug logging ------------------------------------------------------------------------------------------------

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
        old->jobs[old->described++] = (OldJob){
                .function = function,
                .rva = function
                           ? wsmod_game_image_rva_of((const void*)job->function)
                           : wsmod_game_image_rva_of(*(const void* const*)job->work),
                .age_ms = age_ms,
                .state = atomic_load(&job->state),
                .references = atomic_load(&job->references),
            };
    }
}

/// The logging thread: every 10 seconds, the counts (debug_log_counts) and the old jobs (debug_check). Logs from its
/// own thread, never while the game waits on a light job.
///
/// @param unused  Nothing.
/// @return Nothing: it runs until the game exits.
static DWORD WINAPI log_loop(void* unused) {
    (void)unused;
    for (;;) {
        Sleep(WSMOD_LOG_INTERVAL_MS);
        if (g_options.debug_log_counts) {
            wsmod_log("texture_jobs: in 10 s, light jobs made: %u header reads and data reads, %u header jobs, %u "
                      "decode jobs, %u texture makings; refused %u; live now %lld",
                      atomic_exchange(&g_made_read, 0), atomic_exchange(&g_made_header, 0),
                      atomic_exchange(&g_made_decode, 0), atomic_exchange(&g_made_texture, 0),
                      atomic_exchange(&g_refused, 0), (long long)wsmod_light_jobs_live());
        }
        if (g_options.debug_check) {
            OldJobs old = {.now = GetTickCount64()};
            wsmod_light_jobs_visit(visit_job, &old);
            for (uint32_t index = 0; index < old.described; index++) {
                const OldJob* job = &old.jobs[index];
                wsmod_log("texture_jobs: CHECK: a %s job (rva 0x%x) is %llu ms old, state %u, %d references",
                          job->function ? "function" : "object", job->rva, (unsigned long long)job->age_ms,
                          (unsigned)job->state, (int)job->references);
            }
            if (old.old != 0) {
                wsmod_log("texture_jobs: CHECK: %u light jobs older than %llu ms", old.old,
                          (unsigned long long)OLD_JOB_MS);
            }
        }
    }
    return 0;
}

// ---- the off switch -----------------------------------------------------------------------------------------------

/// Looks for the off switch's file.
///
/// @return Whether it came or went.
static bool look_at_switch() {
    const bool changed = wsmod_file_switch_changed(&g_off_switch, GetTickCount64());
    if (changed) {
        atomic_store(&g_off, g_off_switch.on);
    }
    return changed;
}

/// The off switch's thread.
///
/// @param unused  Nothing.
/// @return Nothing: it runs until the game exits.
static DWORD WINAPI watch_loop(void* unused) {
    (void)unused;
    for (;;) {
        Sleep(WSMOD_FILE_LOOK_INTERVAL_MS);
        if (look_at_switch()) {
            wsmod_log("texture_jobs: %s", jobs_off()
                                              ? "off (" OFF_SWITCH_PATH " is there): new loads run on the game's jobs"
                                              : "on again");
        }
    }
    return 0;
}

/// Sets the off switch up, looks at it for the first time and starts its thread.
static void start_switch() {
    if (!wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH)) {
        wsmod_log("texture_jobs: no off switch (the path could not be made)");
        return;
    }
    (void)look_at_switch();
    const HANDLE watcher = CreateThread(nullptr, 0, watch_loop, nullptr, 0, nullptr);
    if (watcher == nullptr) {
        wsmod_log("texture_jobs: no thread for the off switch (error %lu)", GetLastError());
        return;
    }
    CloseHandle(watcher);
}

// ---- start-up -----------------------------------------------------------------------------------------------------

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

/// Checks the game's code and the system, starts the pool, then hooks as one the report (acts only on light jobs),
/// the function-job maker (acts only when the dependency is light), the object-job maker (light makings and light
/// reads) and the loader's header read.
///
/// @param settings  The [texture_jobs] section.
static void apply(const WSModIniSection* settings) {
    char error[160];
    if (!wsmod_texture_jobs_options_read(settings, &g_options, error, sizeof error)) {
        wsmod_log("texture_jobs: [texture_jobs] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_game_image_matches_pattern(MAKE_FUNCTION_JOB_RVA, MAKE_FUNCTION_JOB_START) ||
        !wsmod_game_image_matches_pattern(MAKE_OBJECT_JOB_RVA, MAKE_OBJECT_JOB_START) ||
        !wsmod_game_image_matches_pattern(REPORT_RESULT_RVA, REPORT_RESULT_START) ||
        !wsmod_game_image_matches_pattern(LOADER_READ_HEADER_RVA, LOADER_READ_HEADER_START) ||
        !wsmod_game_image_matches_pattern(BUDGET_LEFT_RVA, BUDGET_LEFT_START)) {
        wsmod_log("texture_jobs: the game's job code is not the build this knows, nothing changed");
        return;
    }
    if (!find_address_waits()) {
        wsmod_log("texture_jobs: WaitOnAddress is missing (Windows 7?), nothing changed");
        return;
    }
    g_job_system = wsmod_game_image_rva_to_ptr(WSMOD_JOB_SYSTEM_POINTER_RVA, sizeof(void*));
    g_budget_left = wsmod_game_image_rva_to_ptr(BUDGET_LEFT_RVA, 1);
    if (g_job_system == nullptr || g_budget_left == nullptr) {
        wsmod_log("texture_jobs: the job system is not in the game's image, nothing changed");
        return;
    }
    const uintptr_t base = wsmod_game_image_base();
    g_header_job = base + HEADER_JOB_RVA;
    g_decode_job = base + DECODE_JOB_RVA;
    g_make_texture_vtable = base + MAKE_TEXTURE_WORK_VTABLE_RVA;
    g_file_read_vtable = base + FILE_READ_WORK_VTABLE_RVA;
    if (g_options.debug_check) {
        g_host.now_ms = host_now_ms;
    }
    InitializeSListHead(&g_free_jobs);
    wsmod_light_jobs_init(&g_host);

    // counted as the other features count theirs, the main thread one of them, though it runs none of this work: so
    // one less of WSMod's, and at least one
    const uint32_t given = wsmod_job_system_threads(g_options.threads_auto, g_options.threads,
                                                    wsmod_process_logical_cpus());
    const uint32_t wanted = given > 1 ? given - 1 : 1;
    uint32_t started = 0;
    for (uint32_t index = 0; index < wanted; index++) {
        const HANDLE thread = CreateThread(nullptr, 0, pool_loop, nullptr, 0, nullptr);
        if (thread != nullptr) {
            CloseHandle(thread);
            started++;
        }
    }
    if (started == 0) {
        wsmod_log("texture_jobs: no thread could be started (error %lu), nothing changed", GetLastError());
        return;
    }

    start_switch();
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, REPORT_RESULT_RVA, (void*)report_detour, (void**)&g_real_report);
    wsmod_hook_list_add(&hooks, MAKE_FUNCTION_JOB_RVA, (void*)make_function_detour, (void**)&g_real_make_function);
    wsmod_hook_list_add(&hooks, MAKE_OBJECT_JOB_RVA, (void*)make_object_detour, (void**)&g_real_make_object);
    wsmod_hook_list_add(&hooks, LOADER_READ_HEADER_RVA, (void*)loader_read_header_detour,
                        (void**)&g_real_loader_read_header);
    if (!wsmod_hook_list_install(&hooks, "texture_jobs")) {
        wsmod_log("texture_jobs: hook failed, the texture loader's jobs stay the game's");
        return;
    }
    if (g_options.debug_log_counts || g_options.debug_check) {
        const HANDLE logger = CreateThread(nullptr, 0, log_loop, nullptr, 0, nullptr);
        if (logger == nullptr) {
            wsmod_log("texture_jobs: no thread for the debug logging (error %lu)", GetLastError());
        }
        else {
            CloseHandle(logger);
        }
    }
    wsmod_log("texture_jobs: the texture loader's jobs run on %u threads of WSMod's own%s", started,
              jobs_off() ? "; off for now (" OFF_SWITCH_PATH " is there)" : "");
}

/// The defaults it changed: off until 0.2.0, so an older settings.ini's "enabled = no" is that old default.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.2.0", .key = "enabled", .value = "no"},
        {},
    };

const WSModFeature wsmod_texture_jobs_feature = {
        .name = "texture_jobs",
        .enabled_by_default = true,
        .description = WSMOD_TEXTURE_JOBS_DESCRIPTION,
        .default_settings = WSMOD_TEXTURE_JOBS_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_TEXTURE_JOBS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_TEXTURE_JOBS_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
