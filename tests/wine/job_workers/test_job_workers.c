// test_job_workers.c - test of `job_workers` as a whole, on stand-ins for the game's job system
//
// A Windows program, run under Wine by run_wine_test.sh. The pieces of the game's code that are written over are here
// byte for byte, in a small function around each, and run after the feature has changed them. The job system is a
// stand-in: its queue has one job at a time, and its semaphore only counts.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "core/job_system.h"
#include "performance/job_workers/job_workers.h"
#include "platform/files.h"
#include "platform/game/image.h"
#include "platform/game/job_layout.h"
#include "platform/game/time_limit.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/memory.h"
#include "platform/process.h"

#include <windows.h>

#include <stdint.h>
#include <string.h>

/// Where the feature looks for the game's code (build 16042).
static constexpr uint32_t LIMIT_RVA = 0x1c80d7;
static constexpr uint32_t HANDOFF_RVA = 0x3109ea;
static constexpr uint32_t UPDATE_LOOP_RVA = 0x310e70;
static constexpr uint32_t FAR_LAND_SORT_RVA = 0x370f91;
static constexpr uint32_t SQUARES_SORT_RVA = 0x3715e4;
static constexpr uint32_t WORKER_JOB_WAIT_RVA = 0x1c7b70;
static constexpr uint32_t PICK_RVA = 0x1d76e0;
static constexpr uint32_t RUN_RVA = 0x1c89c0;
static constexpr uint32_t SEMAPHORE_RELEASE_RVA = 0x1a03d0;
static constexpr uint32_t SEMAPHORE_WAIT_RVA = 0x1a03f0;

static constexpr uint32_t LOGICAL_CPUS = 16;
static constexpr uint32_t CORES = 6;

/// The pool's sizing: puts the logical CPUs (ecx) where GetSystemInfo leaves them, then the game's lines, and returns
/// the count they give.
static const uint8_t LIMIT_CODE[] = {
        0x48, 0x83, 0xec, 0x68, // sub rsp, 0x68
        0x89, 0x4c, 0x24, 0x50, // mov [rsp + 0x50], ecx
        0x8b, 0x44, 0x24, 0x50, 0xb9, 0x20, 0x00, 0x00, 0x00, 0x3b, 0xc1, 0x0f, 0x47, 0xc1, // the game's
        0x48, 0x83, 0xc4, 0x68, // add rsp, 0x68
        0xc3, // ret
    };
static constexpr size_t LIMIT_AT = 8;

/// The object update's hand-off, with the traversal (rcx) in rdi and 1 in r12 as the game has them. The game's own call
/// of the update loop is relative, so it would go astray here: it must not be reached.
static const uint8_t HANDOFF_CODE[] = {
        0x57, // push rdi
        0x41, 0x54, // push r12
        0x48, 0x83, 0xec, 0x28, // sub rsp, 0x28
        0x48, 0x89, 0xcf, // mov rdi, rcx
        0x41, 0xbc, 0x01, 0x00, 0x00, 0x00, // mov r12d, 1
        0x4c, 0x39, 0xa7, 0xa0, 0x00, 0x00, 0x00, 0x76, 0x1c, 0x48, 0x8b, 0x8f, 0x28, 0x02, 0x00, 0x00, // the game's
        0x48, 0x8b, 0x01, 0xff, 0x50, 0x58, 0x48, 0x8b, 0x8f, 0x28, 0x02, 0x00, 0x00, 0x48, 0x8b, 0x01,
        0xff, 0x50, 0x70, 0xeb, 0x0a, 0x33, 0xd2, 0x48, 0x8b, 0xcf, 0xe8, 0x57, 0x04, 0x00, 0x00,
        0x48, 0x89, 0xf8, // mov rax, rdi
        0x48, 0x83, 0xc4, 0x28, // add rsp, 0x28
        0x41, 0x5c, // pop r12
        0x5f, // pop rdi
        0xc3, // ret
    };
static constexpr size_t HANDOFF_AT = 16;

/// A sort of the land's squares, with the number of pieces (rcx) in rsi as the game has it. Returns WHOLE where the
/// game calls its list sort, and IN_JOBS where it goes on to cut the list up.
static const uint8_t SORT_CODE[] = {
        0x56, // push rsi
        0x48, 0x89, 0xce, // mov rsi, rcx
        0x48, 0x83, 0xfe, 0x01, 0x75, 0x10, 0x45, 0x33, 0xc9, 0x49, 0x8b, 0xd2, 0xe8, // the game's
        0x0c, 0x00, 0x00, 0x00, // (the call's distance, to the function at the end)
        0xeb, 0x08, // jmp done
        0x90, 0x90, 0x90,
        0xb8, 0x02, 0x00, 0x00, 0x00, // pieces: mov eax, IN_JOBS
        0x5e, // done: pop rsi
        0xc3, // ret
        0xb8, 0x01, 0x00, 0x00, 0x00, // mov eax, WHOLE
        0xc3, // ret
    };
static constexpr size_t SORT_AT = 4;
enum { WHOLE = 1, IN_JOBS = 2 };
/// Where the two sorts are in g_code.
static constexpr size_t FAR_LAND_SORT = 0x200;
static constexpr size_t SQUARES_SORT = 0x280;

typedef uint32_t SizePool(uint32_t logical_cpus);
typedef uint32_t SortList(uint64_t pieces);
typedef uint8_t* HandOff(uint8_t* traversal);
typedef uint64_t WorkerJobWait(uint8_t* job, WSModGameTimeLimit* limit);

static uint8_t* g_code; ///< A page that can run: LIMIT_CODE, HANDOFF_CODE at 0x100, and SORT_CODE twice.
static WorkerJobWait* g_detour; ///< What the feature hooked the wait with.
static bool g_known_build = true; ///< Whether the checks of the code by its bytes pass.
static bool g_off; ///< The off switch's file is there.

// the job system
static alignas(16) uint8_t g_system[0x100];
static uint8_t* g_system_pointer = g_system;
static int g_tokens; ///< The semaphore's.
static int g_lock_depth;
static uint8_t* g_queued; ///< The one job on the queues.
static alignas(16) uint8_t g_job[0x100];
static alignas(16) uint8_t g_other_job[0x100];
static uint32_t g_record[4]; ///< The main thread's record.

// what happened
static char g_order[64]; ///< One letter for each thing, in order.
static uint32_t g_instances_run; ///< One bit for each instance of g_job.
static int g_waits_inside; ///< How many more waits the instances of g_job start.

/// Notes that something happened.
///
/// @param letter  What.
static void note(const char letter) {
    const size_t length = strlen(g_order);
    if (length + 1 < sizeof g_order) {
        g_order[length] = letter;
        g_order[length + 1] = '\0';
    }
}

/// Reads a number of a game object's.
///
/// @param at  Where.
/// @return It.
static uint32_t number_at(const uint8_t* at) {
    uint32_t number;
    memcpy(&number, at, sizeof number);
    return number;
}

/// Writes a number into a game object.
///
/// @param at      Where.
/// @param number  It.
static void set_number(uint8_t* at, const uint32_t number) {
    memcpy(at, &number, sizeof number);
}

/// Writes a pointer into a game object.
///
/// @param at       Where.
/// @param pointer  It.
static void set_pointer(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

// the game's functions

/// FUN_1401a03f0: takes a token if there is one.
static bool semaphore_wait([[maybe_unused]] void* semaphore, const uint32_t timeout_ms) {
    CHECK(timeout_ms == 0); // the main thread only looks
    if (g_tokens == 0) {
        return false;
    }
    g_tokens--;
    return true;
}

/// FUN_1401a03d0: gives tokens back.
static void semaphore_release([[maybe_unused]] void* semaphore, const int count) {
    g_tokens += count;
}

/// The semaphore: slots 2 and 3 are the ones used.
static const void* const SEMAPHORE_METHODS[] = {
        nullptr, nullptr, (const void*)semaphore_release, (const void*)semaphore_wait,
    };
static const void* const* g_semaphore = SEMAPHORE_METHODS;

/// FUN_14003d8f0.
static void* lock(void** holder, void* game_lock) {
    CHECK(game_lock == g_system + 0x08);
    g_lock_depth++;
    return holder;
}

/// FUN_14003d880.
static void unlock([[maybe_unused]] void** holder) {
    g_lock_depth--;
}

/// FUN_1401d76e0: the current job, or the queued one made current and running.
static uint8_t* pick(uint8_t* queues) {
    CHECK(g_lock_depth == 1);
    CHECK(queues == g_system + 0x78);
    uint8_t* current;
    memcpy(&current, g_system + 0xa8, sizeof current);
    if (!current && g_queued) {
        current = g_queued;
        g_queued = nullptr;
        set_pointer(g_system + 0xa8, current);
        set_number(current + WSMOD_JOB_STATE, 3);
    }
    return current;
}

/// FUN_1401c89c0: runs an instance; the job is done with its last. An instance of g_job may wait for the job itself, as
/// one that waits for another would.
static void run([[maybe_unused]] const uint32_t unused, void* record, uint8_t* job, const uint32_t instance) {
    CHECK(g_lock_depth == 0);
    CHECK(record == g_record);
    note(job == g_job ? 'r' : 'o');
    if (job == g_job) {
        CHECK((g_instances_run & 1u << instance) == 0); // each once
        g_instances_run |= 1u << instance;
    }
    if (g_waits_inside > 0) {
        g_waits_inside--;
        set_number(g_job + WSMOD_JOB_STATE, WSMOD_JOB_QUEUED);
        WSModGameTimeLimit no_limit = {.ms = -1};
        (void)g_detour(g_job, &no_limit);
    }
    const uint32_t left = number_at(job + 0x14) - 1;
    set_number(job + 0x14, left);
    if (left == 0) {
        set_number(job + WSMOD_JOB_STATE, WSMOD_JOB_DONE);
    }
}

/// FUN_1401c7b70: only noted.
static uint64_t real_wait([[maybe_unused]] uint8_t* job, [[maybe_unused]] WSModGameTimeLimit* limit) {
    note('w');
    return 7;
}

/// FUN_140310e70: only noted.
static void update_loop([[maybe_unused]] uint8_t* traversal) {
    note('u');
}

/// The update job's start (vtable +0x58) and wait (+0x70).
static void update_job_start([[maybe_unused]] void* job) {
    note('s');
}

/// See update_job_start.
static void update_job_wait([[maybe_unused]] void* job) {
    note('w');
}

// the platform

/// Drops the line.
void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// Where the stand-ins are.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t length) {
    switch (rva) {
        case LIMIT_RVA:
            return g_code + LIMIT_AT;
        case HANDOFF_RVA:
            return g_code + 0x100 + HANDOFF_AT;
        case FAR_LAND_SORT_RVA:
            return g_code + FAR_LAND_SORT + SORT_AT;
        case SQUARES_SORT_RVA:
            return g_code + SQUARES_SORT + SORT_AT;
        case UPDATE_LOOP_RVA:
            return (void*)update_loop;
        case PICK_RVA:
            return (void*)pick;
        case RUN_RVA:
            return (void*)run;
        case SEMAPHORE_RELEASE_RVA:
            return (void*)semaphore_release;
        case SEMAPHORE_WAIT_RVA:
            return (void*)semaphore_wait;
        case WSMOD_GAME_LOCK_RVA:
            return (void*)lock;
        case WSMOD_GAME_UNLOCK_RVA:
            return (void*)unlock;
        case WSMOD_JOB_SYSTEM_POINTER_RVA:
            return &g_system_pointer;
        default:
            return nullptr;
    }
}

/// Compares the code that is here byte for byte; of the other functions, says what the test wants.
bool wsmod_game_image_matches(const uint32_t rva, const void* bytes, const size_t size) {
    if (g_known_build && (rva == LIMIT_RVA || rva == HANDOFF_RVA || rva == FAR_LAND_SORT_RVA ||
        rva == SQUARES_SORT_RVA)) {
        return memcmp(wsmod_game_image_rva_to_ptr(rva, size), bytes, size) == 0;
    }
    return g_known_build;
}

/// Writes: the page can be written.
bool wsmod_memory_write_code(void* destination, const uint8_t* source, const size_t length) {
    memcpy(destination, source, length);
    return true;
}

/// Keeps the detour.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == WORKER_JOB_WAIT_RVA);
    g_detour = (WorkerJobWait*)detour;
    *original = (void*)real_wait;
    return true;
}

/// As the test says.
uint32_t wsmod_process_physical_cores() {
    return CORES;
}

/// As the test says.
uint32_t wsmod_process_logical_cpus() {
    return LOGICAL_CPUS;
}

/// Nothing to set up.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, [[maybe_unused]] const char* relative) {
    return true;
}

/// As the test says.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool changed = file_switch->on != g_off;
    file_switch->on = g_off;
    return changed;
}

// the tests

/// Applies the feature with a section, as the core does.
static bool apply(const WSModIniSection* section, [[maybe_unused]] void* out, [[maybe_unused]] char* err,
                  [[maybe_unused]] const size_t err_size) {
    wsmod_job_workers_feature.apply(section);
    return true;
}

/// Puts the game's code back and applies the feature.
///
/// @param settings  The section's lines.
static void start(const char* settings) {
    char err[256];
    memcpy(g_code, LIMIT_CODE, sizeof LIMIT_CODE);
    memcpy(g_code + 0x100, HANDOFF_CODE, sizeof HANDOFF_CODE);
    memcpy(g_code + FAR_LAND_SORT, SORT_CODE, sizeof SORT_CODE);
    memcpy(g_code + SQUARES_SORT, SORT_CODE, sizeof SORT_CODE);
    g_detour = nullptr;
    CHECK(read_options("job_workers", settings, apply, nullptr, err, sizeof err));
}

/// How many workers the game would start.
///
/// @param logical_cpus  What GetSystemInfo says.
/// @return The count.
static uint32_t pool_size(const uint32_t logical_cpus) {
    return ((SizePool*)(void*)g_code)(logical_cpus);
}

/// Sorts a list through the game's code.
///
/// @param sort    Which sort: where it is in g_code.
/// @param pieces  How many pieces the game would cut the list into.
/// @return WHOLE or IN_JOBS.
static uint32_t sort_list(const size_t sort, const uint64_t pieces) {
    return ((SortList*)(void*)(g_code + sort))(pieces);
}

/// A build it does not know is left as it is, and no count is said.
static void test_other_build() {
    g_known_build = false;
    start("");
    CHECK(memcmp(g_code, LIMIT_CODE, sizeof LIMIT_CODE) == 0);
    CHECK(memcmp(g_code + 0x100, HANDOFF_CODE, sizeof HANDOFF_CODE) == 0);
    CHECK(!g_detour);
    CHECK(wsmod_job_system_workers() == 0);
    CHECK(pool_size(16) == 16); // the game's own
    CHECK(pool_size(64) == 32);
    CHECK(sort_list(FAR_LAND_SORT, 1) == WHOLE && sort_list(FAR_LAND_SORT, 2) == IN_JOBS); // the game's own
    CHECK(sort_list(SQUARES_SORT, 1) == WHOLE && sort_list(SQUARES_SORT, 2) == IN_JOBS);
    g_known_build = true;
}

/// The game starts as many workers as wanted, never more than its CPUs, and the other features are told.
static void test_worker_count() {
    start("workers = 3\n");
    CHECK(pool_size(LOGICAL_CPUS) == 3);
    CHECK(pool_size(2) == 2); // the game still takes the smaller
    CHECK(wsmod_job_system_workers() == 3);
    start("workers = 40\n");
    CHECK(pool_size(LOGICAL_CPUS) == LOGICAL_CPUS);
    start("workers = auto\n");
    CHECK(pool_size(LOGICAL_CPUS) == CORES);
    CHECK(wsmod_job_system_workers() == CORES);
}

/// Runs a level of the object update through the game's code.
///
/// @param objects  How many it has.
/// @return What happened, in order.
static const char* run_level(const uint64_t objects) {
    static const void* methods[16];
    methods[0x58 / 8] = (const void*)update_job_start;
    methods[0x70 / 8] = (const void*)update_job_wait;
    static const void* const* job = methods;
    static alignas(16) uint8_t traversal[0x300];
    memcpy(traversal + 0xa0, &objects, sizeof objects);
    set_pointer(traversal + 0x228, &job);
    g_order[0] = '\0';
    CHECK(((HandOff*)(void*)(g_code + 0x100))(traversal) == traversal); // it comes out after the hand-off, rdi kept
    return g_order;
}

/// Small levels run on the main thread alone; for larger ones the workers start, it takes its share, then waits.
static void test_levels() {
    CHECK(strcmp(run_level(1), "u") == 0);
    CHECK(strcmp(run_level(16), "u") == 0);
    CHECK(strcmp(run_level(17), "suw") == 0);
}

/// Both sorts take every list whole, however many pieces the game would make of it.
static void test_sorts() {
    static const uint64_t PIECES[] = {0, 1, 2, 8};
    for (size_t i = 0; i < sizeof PIECES / sizeof PIECES[0]; i++) {
        CHECK(sort_list(FAR_LAND_SORT, PIECES[i]) == WHOLE);
        CHECK(sort_list(SQUARES_SORT, PIECES[i]) == WHOLE);
    }
}

/// Makes g_job a queued job, the main thread the only one to run it, and forgets what happened.
///
/// @param instances  How many instances it has.
/// @param tokens     How many tokens the semaphore has.
static void queue_job(const uint32_t instances, const int tokens) {
    memset(g_job, 0, sizeof g_job);
    set_number(g_job + 0x10, instances);
    set_number(g_job + 0x14, instances);
    set_number(g_job + WSMOD_JOB_STATE, WSMOD_JOB_QUEUED);
    set_pointer(g_system + 0xa8, nullptr);
    g_queued = g_job;
    g_tokens = tokens;
    g_instances_run = 0;
    g_waits_inside = 0;
    g_order[0] = '\0';
}

/// The job system's current job.
///
/// @return It, or nullptr.
static const uint8_t* current_job() {
    const uint8_t* current;
    memcpy(&current, g_system + 0xa8, sizeof current);
    return current;
}

/// Waits for g_job through the hook.
///
/// @param milliseconds  The limit; negative: no limit.
/// @return What happened, in order.
static const char* wait_for_job(const int32_t milliseconds) {
    WSModGameTimeLimit limit = {.ms = milliseconds};
    CHECK(g_detour(g_job, &limit) == 7); // the game's own answer
    CHECK(g_lock_depth == 0);
    return g_order;
}

/// Waits for g_job on another thread, which has a record in the job system as the workers do.
static DWORD WINAPI wait_elsewhere([[maybe_unused]] void* unused) {
    CHECK(TlsSetValue(number_at(g_system + WSMOD_JOB_SYSTEM_TLS_SLOT), g_record));
    (void)wait_for_job(-1);
    return 0;
}

/// On the main thread a queued job is run before the game's wait, each instance once, and nothing is left behind.
static void test_help() {
    queue_job(3, 3);
    CHECK(strcmp(wait_for_job(-1), "rrrw") == 0);
    CHECK(g_instances_run == 0b111);
    CHECK(g_tokens == 0 && !current_job());

    queue_job(3, 2); // a worker has been given one: that instance is left for it
    CHECK(strcmp(wait_for_job(-1), "rrw") == 0);
    CHECK(current_job() == g_job);

    queue_job(3, 0); // idle workers were given all
    CHECK(strcmp(wait_for_job(-1), "w") == 0);

    queue_job(1, 1); // nothing queued for the token: it goes back, or a worker would miss it
    g_queued = nullptr;
    CHECK(strcmp(wait_for_job(-1), "w") == 0);
    CHECK(g_tokens == 1);

    queue_job(1, 2); // another job is being given out: its instance comes first
    memset(g_other_job, 0, sizeof g_other_job);
    set_number(g_other_job + 0x10, 1);
    set_number(g_other_job + 0x14, 1);
    set_pointer(g_system + 0xa8, g_other_job);
    CHECK(strcmp(wait_for_job(-1), "orw") == 0);
}

/// Waits that are not helped: with a time limit, for a job that runs already, off the main thread, switched off, and
/// with a semaphore that is not the one it knows.
static void test_no_help() {
    queue_job(1, 1);
    CHECK(strcmp(wait_for_job(5), "w") == 0);

    queue_job(1, 1);
    set_number(g_job + WSMOD_JOB_STATE, 3);
    CHECK(strcmp(wait_for_job(-1), "w") == 0);

    queue_job(1, 1);
    const HANDLE thread = CreateThread(nullptr, 0, wait_elsewhere, nullptr, 0, nullptr);
    CHECK(thread && WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
    CHECK(strcmp(g_order, "w") == 0);

    queue_job(1, 1);
    g_off = true;
    CHECK(strcmp(wait_for_job(-1), "w") == 0);
    g_off = false;
    CHECK(strcmp(wait_for_job(-1), "wrw") == 0); // and on again

    const void* const other_wait[4] = {nullptr, nullptr, (const void*)semaphore_release, nullptr};
    g_semaphore = other_wait;
    queue_job(1, 1);
    CHECK(strcmp(wait_for_job(-1), "w") == 0);
    const void* const other_release[4] = {nullptr, nullptr, nullptr, (const void*)semaphore_wait};
    g_semaphore = other_release;
    queue_job(1, 1);
    CHECK(strcmp(wait_for_job(-1), "w") == 0);
    g_semaphore = SEMAPHORE_METHODS;
}

/// A job that waits in turn is helped from there too, but not deeper than four waits.
static void test_depth() {
    queue_job(8, 8);
    g_waits_inside = 6;
    CHECK(strncmp(wait_for_job(-1), "rrrrw", 5) == 0);
}

/// Sets the stand-ins up and runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_code = VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    const DWORD slot = TlsAlloc();
    if (!g_code || slot == TLS_OUT_OF_INDEXES || !TlsSetValue(slot, g_record)) {
        puts("FAILED: no memory for the stand-ins");
        return 1;
    }
    memcpy(g_system + WSMOD_JOB_SYSTEM_TLS_SLOT, &slot, sizeof slot);
    set_pointer(g_system + 0xb0, &g_semaphore);
    test_other_build();
    test_worker_count();
    test_levels();
    test_sorts();
    test_help();
    test_no_help();
    test_depth();
    start("debug_log_levels = yes\n"); // the same with the counts
    test_levels();
    test_help();
    return check_report();
}
