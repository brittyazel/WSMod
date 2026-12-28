// test_job_signals.c - test of `job_signals` as a whole, on stand-ins for the game's events and jobs
//
// A Windows program, run under Wine by run_wine_test.sh. A piece of memory stands in for the game's image: the places
// the feature looks at are filled in, with the job constructor's call of the event maker at its own address, as the
// feature tells a job's event by it. Jobs are made, done, waited for, used again and let go by several threads, in the
// order the game does it: marked done and signalled together, under one lock.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/job_signals/job_signals.h"
#include "platform/files.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <windows.h>

#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/// Where the feature looks in the game (build 16042).
static constexpr uint32_t EVENT_MAKE_RVA = 0x1a1070;
static constexpr uint32_t EVENT_SET_RVA = 0x1a0020;
static constexpr uint32_t EVENT_RESET_RVA = 0x1a0030;
static constexpr uint32_t EVENT_WAIT_RVA = 0x1a0040;
static constexpr uint32_t JOB_EVENT_CALL_RVA = 0x1c5d47;
static constexpr uint32_t ALLOCATE_RVA = 0x18b280;
static constexpr uint32_t EVENT_METHODS_RVA = 0xb5e790;
static constexpr size_t IMAGE_SIZE = 0xb5f000;

/// The job constructor around its call: hands on what it is given, and 0 for the maker's fifth argument.
static const uint8_t CONSTRUCTOR_CODE[] = {
        0x48, 0x83, 0xec, 0x38, // sub rsp, 0x38
        0x48, 0xc7, 0x44, 0x24, 0x20, 0x00, 0x00, 0x00, 0x00, // mov qword [rsp + 0x20], 0
        0xe8, 0x24, 0xb3, 0xfd, 0xff, // call FUN_1401a1070    (the game's)
        0x48, 0x83, 0xc4, 0x38, // add rsp, 0x38
        0xc3, // ret
    };
static constexpr uint32_t CONSTRUCTOR_RVA = JOB_EVENT_CALL_RVA - 13;

/// An event of the game's.
typedef struct {
    const void* const* methods;
    _Atomic int32_t references;
    uint32_t unused; ///< Left as the memory was, as the game does.
    HANDLE handle;
} Event;

typedef int32_t EventMake(void** out, int32_t manual_reset, int32_t initially_set, const int16_t* name,
                          int32_t name_number);
typedef int32_t MakeForJob(void** out, int32_t manual_reset, int32_t initially_set, const int16_t* name);
typedef uint64_t EventSignal(Event* event);
typedef uint64_t EventWait(Event* event, uint32_t timeout_ms);

static uint8_t* g_image;
static bool g_known_build;
static atomic_bool g_off; ///< The off switch's file is there.
static char g_log[2048]; ///< Every line so far.
static atomic_int g_objects; ///< Event objects there are.
static atomic_int g_handles; ///< System events there are.
static atomic_int g_handles_made; ///< System events made so far.

// what the feature hooked with
static EventMake* g_make;
static EventSignal* g_set;
static EventSignal* g_reset;
static EventWait* g_wait;

// the game's functions

/// FUN_14018b280: memory that is not cleared.
static void* game_allocate(const size_t size, [[maybe_unused]] const uint32_t alignment) {
    void* memory = malloc(size);
    if (memory != nullptr) {
        memset(memory, 0xaa, size); // 0xaaaaaaaa reads as a gate where nobody writes the word
        atomic_fetch_add(&g_objects, 1);
    }
    return memory;
}

/// FUN_1401a1070.
static int32_t game_make(void** out, const int32_t manual_reset, const int32_t initially_set,
                         [[maybe_unused]] const int16_t* name, [[maybe_unused]] const int32_t name_number) {
    Event* event = game_allocate(sizeof *event, 0);
    event->methods = (const void* const*)(g_image + EVENT_METHODS_RVA);
    atomic_store(&event->references, 1);
    event->handle = CreateEventW(nullptr, manual_reset, initially_set, nullptr);
    atomic_fetch_add(&g_handles, 1);
    atomic_fetch_add(&g_handles_made, 1);
    *out = event;
    return 0;
}

/// FUN_14019ff10, the event's slot 1.
static void game_release(Event* event) {
    if (atomic_fetch_sub(&event->references, 1) == 1) {
        if (event->handle != nullptr) {
            CloseHandle(event->handle);
            atomic_fetch_sub(&g_handles, 1);
        }
        memset(event, 0xdd, sizeof *event);
        free(event);
        atomic_fetch_sub(&g_objects, 1);
    }
}

/// FUN_1401a0020.
static uint64_t game_set(Event* event) {
    CHECK(event->handle != nullptr);
    return (uint64_t)SetEvent(event->handle);
}

/// FUN_1401a0030.
static uint64_t game_reset(Event* event) {
    CHECK(event->handle != nullptr);
    return (uint64_t)ResetEvent(event->handle);
}

/// FUN_1401a0040.
static uint64_t game_wait(Event* event, const uint32_t timeout_ms) {
    CHECK(event->handle != nullptr);
    return WaitForSingleObject(event->handle, timeout_ms) == WAIT_OBJECT_0 ? 1 : 0;
}

// the platform

/// Keeps the line.
void wsmod_log(const char* format, ...) {
    const size_t used = strlen(g_log);
    va_list arguments;
    va_start(arguments, format);
    (void)vsnprintf(g_log + used, sizeof g_log - used, format, arguments);
    va_end(arguments);
}

/// Where the stand-in for the game is.
uintptr_t wsmod_game_image_base() {
    return (uintptr_t)g_image;
}

/// See wsmod_game_image_base.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t length) {
    return g_image + rva;
}

/// As the test says.
bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return g_known_build;
}

/// Writes a jump to a function into the stand-in for the game's image.
///
/// @param rva       Where.
/// @param function  To what.
static void put_function(const uint32_t rva, const void* function) {
    static const uint8_t LOAD_ADDRESS[] = {0x48, 0xb8}; // mov rax, the 8 bytes that follow
    static const uint8_t JUMP[] = {0xff, 0xe0}; // jmp rax
    uint8_t* at = g_image + rva;
    memcpy(at, LOAD_ADDRESS, sizeof LOAD_ADDRESS);
    memcpy(at + 2, &function, sizeof function);
    memcpy(at + 10, JUMP, sizeof JUMP);
}

/// Adds to the list.
void wsmod_hook_list_add(WSModHookList* list, const uint32_t rva, void* detour, void** original) {
    const WSModHookTarget target = {.rva = rva, .detour = detour, .original = original};
    list->targets[list->count++] = target;
}

/// Keeps each detour, has the maker's address lead to its detour, and gives the stand-in for what each replaces.
bool wsmod_hook_list_install(const WSModHookList* list, [[maybe_unused]] const char* owner) {
    CHECK(list->count == 4);
    for (size_t index = 0; index < list->count; index++) {
        const WSModHookTarget* target = &list->targets[index];
        switch (target->rva) {
            case EVENT_MAKE_RVA:
                g_make = (EventMake*)target->detour;
                put_function(EVENT_MAKE_RVA, target->detour);
                *target->original = (void*)game_make;
                break;
            case EVENT_SET_RVA:
                g_set = (EventSignal*)target->detour;
                *target->original = (void*)game_set;
                break;
            case EVENT_RESET_RVA:
                g_reset = (EventSignal*)target->detour;
                *target->original = (void*)game_reset;
                break;
            case EVENT_WAIT_RVA:
                g_wait = (EventWait*)target->detour;
                *target->original = (void*)game_wait;
                break;
            default:
                CHECK(false);
        }
    }
    return true;
}

/// Nothing to set up.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, const char* relative) {
    CHECK(strcmp(relative, "wsmod\\job_signals_off") == 0);
    return true;
}

/// As the test says.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool off = atomic_load(&g_off);
    const bool changed = file_switch->on != off;
    file_switch->on = off;
    return changed;
}

// the tests

/// Makes an event as the job constructor does.
///
/// @return It.
static Event* job_event() {
    void* event = nullptr;
    CHECK(((MakeForJob*)(void*)(g_image + CONSTRUCTOR_RVA))(&event, 1, 0, nullptr) == 0);
    return event;
}

/// Another build of the game: nothing is hooked.
static void test_other_build() {
    g_known_build = false;
    wsmod_job_signals_feature.apply(nullptr);
    CHECK(g_make == nullptr);
    CHECK(strstr(g_log, "not the build this knows, nothing changed") != nullptr);
    g_known_build = true;
    wsmod_job_signals_feature.apply(nullptr);
    CHECK(g_make != nullptr && g_set != nullptr && g_reset != nullptr && g_wait != nullptr);
}

/// A job's event has no system event, and does what one does.
static void test_job_event() {
    Event* event = job_event();
    CHECK(event->handle == nullptr && atomic_load(&event->references) == 1);
    CHECK(event->methods == (const void* const*)(g_image + EVENT_METHODS_RVA));
    CHECK(g_wait(event, 0) == 0);
    const uint64_t start = GetTickCount64();
    CHECK(g_wait(event, 50) == 0);
    CHECK(GetTickCount64() - start >= 30);
    CHECK(g_set(event) == 1);
    CHECK(g_wait(event, 0) == 1 && g_wait(event, 50) == 1 && g_wait(event, INFINITE) == 1);
    CHECK(g_reset(event) == 1 && g_wait(event, 0) == 0);
    game_release(event);
    CHECK(atomic_load(&g_objects) == 0 && atomic_load(&g_handles_made) == 0);
}

/// Any other event stays the game's: asked for from elsewhere, or not as a job's is.
static void test_other_events() {
    static const int16_t NAME[] = {'a', 0};
    MakeForJob* constructor = (MakeForJob*)(void*)(g_image + CONSTRUCTOR_RVA);
    void* events[4] = {};
    CHECK(g_make(&events[0], 1, 0, nullptr, 0) == 0);
    CHECK(constructor(&events[1], 0, 0, nullptr) == 0);
    CHECK(constructor(&events[2], 1, 1, nullptr) == 0);
    CHECK(constructor(&events[3], 1, 0, NAME) == 0);
    CHECK(g_wait(events[2], 0) == 1); // made signalled
    for (size_t i = 0; i < sizeof events / sizeof events[0]; i++) {
        Event* event = events[i];
        CHECK(event->handle != nullptr);
        CHECK(g_set(event) == 1 && WaitForSingleObject(event->handle, 0) == WAIT_OBJECT_0);
        CHECK(g_set(event) == 1 && g_wait(event, INFINITE) == 1);
        CHECK(g_reset(event) == 1 && g_wait(event, 0) == 0);
        game_release(event);
    }
    CHECK(atomic_load(&g_objects) == 0 && atomic_load(&g_handles) == 0);
}

// a small job system

/// How many threads do the jobs, how many ask for them, and how often each does.
enum { WORKERS = 4, ASKERS = 4, ROUNDS = 6000, QUEUE = 64 };

/// A job.
typedef struct {
    Event* event;
    _Atomic int32_t references;
    atomic_int done;
    uint32_t round; ///< What it is asked for.
    uint32_t result; ///< The round it was last done for.
} Job;

static SRWLOCK g_lock = SRWLOCK_INIT; ///< The one lock.
static CONDITION_VARIABLE g_more = CONDITION_VARIABLE_INIT;
static Job* g_queue[QUEUE];
static uint32_t g_first, g_last;
static bool g_over;
static atomic_uint g_early, g_missed;

/// Lets go of a job; the last frees it with its event.
///
/// @param job  It.
static void let_go(Job* job) {
    if (atomic_fetch_sub(&job->references, 1) == 1) {
        game_release(job->event);
        free(job);
    }
}

/// Starts a job: queues it, with a reference for the worker.
///
/// @param job  It.
static void start(Job* job) {
    atomic_fetch_add(&job->references, 1);
    AcquireSRWLockExclusive(&g_lock);
    g_queue[g_last++ % QUEUE] = job;
    ReleaseSRWLockExclusive(&g_lock);
    WakeConditionVariable(&g_more);
}

/// Does jobs, and marks each done and signals it under the lock.
///
/// @param unused  Nothing.
/// @return 0.
static DWORD WINAPI worker(void* unused) {
    (void)unused;
    for (;;) {
        AcquireSRWLockExclusive(&g_lock);
        while (g_first == g_last && !g_over) {
            SleepConditionVariableSRW(&g_more, &g_lock, INFINITE, 0);
        }
        if (g_first == g_last) {
            ReleaseSRWLockExclusive(&g_lock);
            return 0;
        }
        Job* job = g_queue[g_first++ % QUEUE];
        ReleaseSRWLockExclusive(&g_lock);
        job->result = job->round;
        AcquireSRWLockExclusive(&g_lock);
        atomic_store(&job->done, 1);
        g_set(job->event);
        ReleaseSRWLockExclusive(&g_lock);
        let_go(job);
    }
}

/// Asks for jobs: one kept and used again, one made new each time, and one that nobody waits for.
///
/// @param unused  Nothing.
/// @return 0.
static DWORD WINAPI asker(void* unused) {
    (void)unused;
    Job* kept = nullptr;
    for (uint32_t round = 1; round <= ROUNDS; round++) {
        for (int kind = 0; kind < 3; kind++) {
            Job* job = kind == 0 ? kept : nullptr;
            if (job == nullptr) {
                job = calloc(1, sizeof *job);
                job->event = job_event();
                atomic_store(&job->references, 1);
            }
            job->round = round;
            start(job);
            if (kind != 2) {
                const bool signaled = g_wait(job->event, round % 2 == 0 ? INFINITE : 5000) != 0;
                atomic_fetch_add(&g_missed, !signaled);
                atomic_fetch_add(&g_early, signaled && job->result != round);
            }
            if (kind == 0) {
                AcquireSRWLockExclusive(&g_lock);
                g_reset(job->event);
                atomic_store(&job->done, 0);
                ReleaseSRWLockExclusive(&g_lock);
                kept = job;
            }
            else {
                let_go(job);
            }
        }
    }
    let_go(kept);
    return 0;
}

/// Turns the off switch again and again.
///
/// @param stop  An event that ends it.
/// @return 0.
static DWORD WINAPI switcher(void* stop) {
    while (WaitForSingleObject(stop, 20) != WAIT_OBJECT_0) {
        atomic_store(&g_off, !atomic_load(&g_off));
    }
    return 0;
}

/// Many jobs from many threads, while the switch is turned: no wait ends early or misses its signal, and nothing is
/// left over.
static void test_jobs() {
    atomic_store(&g_handles_made, 0);
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE workers[WORKERS];
    HANDLE askers[ASKERS];
    for (size_t i = 0; i < WORKERS; i++) {
        workers[i] = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr);
    }
    const HANDLE turning = CreateThread(nullptr, 0, switcher, stop, 0, nullptr);
    for (size_t i = 0; i < ASKERS; i++) {
        askers[i] = CreateThread(nullptr, 0, asker, nullptr, 0, nullptr);
    }
    CHECK(WaitForMultipleObjects(ASKERS, askers, TRUE, 60000) == WAIT_OBJECT_0);
    SetEvent(stop);
    CHECK(WaitForSingleObject(turning, 5000) == WAIT_OBJECT_0);
    AcquireSRWLockExclusive(&g_lock);
    g_over = true;
    ReleaseSRWLockExclusive(&g_lock);
    WakeAllConditionVariable(&g_more);
    CHECK(WaitForMultipleObjects(WORKERS, workers, TRUE, 10000) == WAIT_OBJECT_0);
    CHECK(atomic_load(&g_early) == 0);
    CHECK(atomic_load(&g_missed) == 0);
    CHECK(atomic_load(&g_objects) == 0 && atomic_load(&g_handles) == 0);
}

/// The off switch: a new job gets a system event, one from before keeps doing without.
static void test_off_switch() {
    atomic_store(&g_off, false);
    Sleep(WSMOD_FILE_LOOK_INTERVAL_MS * 2);
    Event* before = job_event();
    atomic_store(&g_off, true);
    Sleep(WSMOD_FILE_LOOK_INTERVAL_MS * 2);
    Event* off = job_event();
    CHECK(before->handle == nullptr && off->handle != nullptr);
    CHECK(g_set(before) == 1 && g_wait(before, INFINITE) == 1);
    CHECK(g_wait(off, 0) == 0 && g_set(off) == 1 && WaitForSingleObject(off->handle, 0) == WAIT_OBJECT_0);
    CHECK(g_wait(off, INFINITE) == 1);
    game_release(before);
    game_release(off);
    CHECK(strstr(g_log, "new jobs get a system event") != nullptr);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_image = VirtualAlloc(nullptr, IMAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    CHECK(g_image != nullptr);
    memcpy(g_image + CONSTRUCTOR_RVA, CONSTRUCTOR_CODE, sizeof CONSTRUCTOR_CODE);
    put_function(ALLOCATE_RVA, (const void*)game_allocate);
    test_other_build();
    test_job_event();
    test_other_events();
    test_off_switch();
    test_jobs();
    return check_report();
}
