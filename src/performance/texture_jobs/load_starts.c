// load_starts.c - the game's texture loader starts, run on a thread of WSMod's (see load_starts.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "load_starts.h"

#include "cost_tally.h"

#include "../../platform/clock.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/spin.h"
#include "../../utils/atomics.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/// FUN_1402aebb0: the texture loader's (C_140b62010) start, from FUN_140279ed0 (the renderer's named texture load,
/// on whichever thread starts the load, nearly always the main one).
static constexpr uint32_t START_RVA = 0x2aebb0;
static constexpr uint8_t START_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x6c, 0x24, 0x20, 0x56, 0x48, 0x83, 0xec, 0x40, 0x8b,
    };
/// FUN_1402b1ae0: the loader's readiness check (its slot 4), from the load's resolve (FUN_1402a1960).
static constexpr uint32_t READY_RVA = 0x2b1ae0;
static constexpr uint8_t READY_BYTES[] = {
        0x40, 0x53, 0x57, 0x41, 0x56, 0x48, 0x83, 0xec, 0x20, 0x83, 0x79, 0x18, 0x00, 0x4c, 0x8b, 0xf2,
    };
static constexpr size_t LOADER_REFERENCES = 0x8; // the loader's reference count (its slots 0 and 1)
static constexpr size_t LOADER_HELD_BACK = 0xc; // 1 while it is parked, over the game's limit of loads under way
static constexpr size_t LOADER_LATE_START = 0x10; // 1 while the readiness check starts a load that was parked

/// The loader's start: the loader, then what FUN_140279ed0 passes on (the file name is a wide string the caller owns).
typedef uint32_t LoaderStart(void* loader, uint32_t kind, const wchar_t* name, uint32_t level, uint32_t flags,
                             uint32_t usage, uint32_t extra);
/// The loader's readiness check: `budget` is a game budget (milliseconds at +0, 0 = do not wait, 0xffffffff = no
/// limit; the start's time at +8), or nullptr. Nonzero when ready; its caller tests the whole register, so it is kept
/// whole.
typedef uint64_t LoaderReady(void* loader, uint32_t* budget);
/// A reference-counted game object's add-ref (slot 0) or release (slot 1).
typedef uint64_t ObjectMethod(void* object);

static LoaderStart* g_real_start;
static LoaderReady* g_real_ready;
static WSModGameBudgetLeft* g_budget_left;

/// A start handed to our thread. `state`: WAITING until someone takes it, RUNNING while it runs, DONE after.
typedef struct {
    _Atomic uint32_t state;
    _Atomic uint32_t generation; // counts the slot's uses, so a waiter can tell its start from a later one
    void* loader;
    uint32_t kind;
    uint32_t level;
    uint32_t flags;
    uint32_t usage;
    uint32_t extra;
    wchar_t* name;
    int64_t queued_at; // counter ticks when it was handed over
} Start;

enum { WAITING = 0, RUNNING = 1, DONE = 2 };

/// The queue: a ring of starts, oldest at g_head. Only g_lock's holder moves g_head and g_tail; a slot is reused only
/// after our thread has finished with it and moved g_head past it.
static constexpr uint32_t RING = 4096;
static Start g_ring[RING];
static uint32_t g_head;
static uint32_t g_tail;
static atomic_uint g_queued; // g_tail - g_head, read without the lock for the quick way out
static SRWLOCK g_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE g_added = CONDITION_VARIABLE_INIT;
static _Thread_local bool g_on_our_thread;

static atomic_bool g_off;
static WSModFileSwitch g_off_switch;
static atomic_uint g_handed, g_ran_by_us, g_ran_by_reader, g_skipped, g_inline, g_not_ready;
static atomic_llong g_run_ticks;
static atomic_llong g_wait_ticks, g_wait_max_ticks; // from handed over to run, by our thread
static atomic_uint g_queue_max;
// the readiness checks' work while starts are queued, counted with debug_log_counts
static bool g_counting;
static atomic_uint g_scans; ///< checks that looked through the queue
static atomic_ullong g_scanned; ///< the queue's entries they looked at
static atomic_llong g_scan_ticks;
static atomic_uint g_reader_waits; ///< checks that waited for our thread's start of their loader
static atomic_uint g_reader_gave_up; ///< of those, the ones whose budget ran out first ("not ready")
static atomic_llong g_reader_wait_ticks, g_reader_wait_max_ticks;
// where the loads' header reads run, and what the main thread spends on them, counted with debug_log_counts
static DWORD g_main_thread; ///< the thread that installs this
static atomic_uint g_parked; ///< starts on our thread that the game parked, over its limit
static atomic_uint g_reads_ours, g_reads_elsewhere; ///< header reads made at once, on our thread and on others
static atomic_uint g_late_elsewhere; ///< header reads of parked loads, not on the main thread
static SRWLOCK g_main_costs_lock = SRWLOCK_INIT; ///< The main thread adds, the logging thread takes.
static WSModCostTally g_main_reads; ///< header reads made at once on the main thread
static WSModCostTally g_main_late_reads; ///< header reads of parked loads on the main thread
static WSModCostTally g_main_checks; ///< readiness checks on the main thread that may not wait (late reads included)
static WSModCostTally g_main_waiting_checks; ///< those that may wait

/// Calls a game object's add-ref (slot 0) or release (slot 1).
///
/// @param object  The object.
/// @param slot    0 or 1.
/// @return What it returns.
static uint64_t call_slot(void* object, const size_t slot) {
    return (*(ObjectMethod* const*)(*(uint8_t* const*)object + slot * sizeof(void*)))(object);
}

/// Reads one of a loader's flags, which other threads may be changing.
///
/// @param loader  The loader.
/// @param offset  Where the flag is.
/// @return Whether it is set.
static bool loader_flag(const void* loader, const size_t offset) {
    return atomic_load_explicit((const _Atomic uint32_t*)((const uint8_t*)loader + offset), memory_order_relaxed) != 0;
}

/// Adds the time since `start` to one of the main thread's tallies.
///
/// @param tally  The tally.
/// @param start  Counter ticks when it began.
static void add_main_cost(WSModCostTally* tally, const int64_t start) {
    const int64_t end = wsmod_clock_ticks();
    const uint64_t second = (uint64_t)(wsmod_clock_ms(end) / 1000.0);
    AcquireSRWLockExclusive(&g_main_costs_lock);
    wsmod_cost_tally_add(tally, end - start, second);
    ReleaseSRWLockExclusive(&g_main_costs_lock);
}

/// Logs one of the main thread's tallies and takes it back to 0.
///
/// @param tally  The tally.
/// @param what   What it counts, for the log.
static void log_main_cost(WSModCostTally* tally, const char* what) {
    AcquireSRWLockExclusive(&g_main_costs_lock);
    const WSModCostTally taken = wsmod_cost_tally_take(tally);
    ReleaseSRWLockExclusive(&g_main_costs_lock);
    wsmod_log("texture_jobs: in 10 s, main thread: %u %s: %.2f ms in all, %.3f ms the longest, %.2f ms in the worst "
              "second", taken.count, what, wsmod_clock_ms(taken.total), wsmod_clock_ms(taken.worst),
              wsmod_clock_ms(taken.worst_second));
}

/// Reads the clock when counting.
int64_t wsmod_load_starts_header_read_begin() {
    return g_counting ? wsmod_clock_ticks() : 0;
}

/// Tells a parked load's read by the loader's late-start flag, and counts it by thread.
void wsmod_load_starts_header_read_end(const void* loader, const int64_t start) {
    if (!g_counting) {
        return;
    }
    const bool late = loader_flag(loader, LOADER_LATE_START);
    if (GetCurrentThreadId() == g_main_thread) {
        add_main_cost(late ? &g_main_late_reads : &g_main_reads, start);
    }
    else if (late) {
        atomic_fetch_add_explicit(&g_late_elsewhere, 1, memory_order_relaxed);
    }
    else {
        atomic_fetch_add_explicit(g_on_our_thread ? &g_reads_ours : &g_reads_elsewhere, 1, memory_order_relaxed);
    }
}

/// Runs a start the caller has taken (its state RUNNING), unless the game has let go of the loader (only our
/// reference left): then there is nothing to start. Marks it DONE.
///
/// @param start  The start.
/// @param ours   Whether our thread runs it (for the counts).
static void run(Start* start, const bool ours) {
    const int32_t references = atomic_load((_Atomic int32_t*)((uint8_t*)start->loader + LOADER_REFERENCES));
    if (references <= 1) {
        atomic_fetch_add_explicit(&g_skipped, 1, memory_order_relaxed);
    }
    else {
        const int64_t before = wsmod_clock_ticks();
        g_real_start(start->loader, start->kind, start->name, start->level, start->flags, start->usage,
                     start->extra);
        atomic_fetch_add_explicit(&g_run_ticks, wsmod_clock_ticks() - before, memory_order_relaxed);
        atomic_fetch_add_explicit(ours ? &g_ran_by_us : &g_ran_by_reader, 1, memory_order_relaxed);
        if (g_counting && loader_flag(start->loader, LOADER_HELD_BACK)) {
            atomic_fetch_add_explicit(&g_parked, 1, memory_order_relaxed);
        }
    }
    atomic_store_explicit(&start->state, DONE, memory_order_release);
}

/// Replacement for the loader's start: copies the name, takes a reference on the loader, queues both for our thread
/// and answers "started". Runs the start in place when off, on our own thread, or when the queue is full.
///
/// @param loader  The loader.
/// @param kind    Passed on.
/// @param name    The file name (the caller's).
/// @param level   Passed on: how many of the texture's finest levels are left out.
/// @param flags   Passed on.
/// @param usage   Passed on.
/// @param extra   Passed on.
/// @return 0 when queued, else what the game's start returns.
static uint32_t start_detour(void* loader, const uint32_t kind, const wchar_t* name, const uint32_t level,
                             const uint32_t flags, const uint32_t usage, const uint32_t extra) {
    if (g_on_our_thread || !name || atomic_load_explicit(&g_off, memory_order_relaxed) ||
        atomic_load_explicit(&g_queued, memory_order_relaxed) >= RING - 1) {
        atomic_fetch_add_explicit(&g_inline, 1, memory_order_relaxed);
        return g_real_start(loader, kind, name, level, flags, usage, extra);
    }
    const size_t length = wcslen(name) + 1;
    wchar_t* copy = malloc(length * sizeof *copy);
    if (!copy) {
        atomic_fetch_add_explicit(&g_inline, 1, memory_order_relaxed);
        return g_real_start(loader, kind, name, level, flags, usage, extra);
    }
    memcpy(copy, name, length * sizeof *copy);
    call_slot(loader, 0);

    AcquireSRWLockExclusive(&g_lock);
    if (g_tail - g_head >= RING - 1) {
        // full after all: another thread queued since the quick look above
        ReleaseSRWLockExclusive(&g_lock);
        call_slot(loader, 1);
        free(copy);
        atomic_fetch_add_explicit(&g_inline, 1, memory_order_relaxed);
        return g_real_start(loader, kind, name, level, flags, usage, extra);
    }
    Start* start = &g_ring[g_tail % RING];
    atomic_fetch_add_explicit(&start->generation, 1, memory_order_relaxed);
    start->loader = loader;
    start->kind = kind;
    start->level = level;
    start->flags = flags;
    start->usage = usage;
    start->extra = extra;
    start->name = copy;
    start->queued_at = wsmod_clock_ticks();
    atomic_store_explicit(&start->state, WAITING, memory_order_release);
    g_tail++;
    const uint32_t queued = atomic_fetch_add_explicit(&g_queued, 1, memory_order_release) + 1;
    wsmod_atomics_raise_u32(&g_queue_max, queued);
    ReleaseSRWLockExclusive(&g_lock);
    WakeConditionVariable(&g_added);
    atomic_fetch_add_explicit(&g_handed, 1, memory_order_relaxed);
    return 0;
}

/// The loader's readiness, with starts still queued. For a loader whose start is: "not ready" when the caller may not
/// wait; otherwise the start runs here, or, if our thread is running it, we wait for it within the caller's budget
/// ("not ready" if it runs out first, as the game's check answers), then the game's check. Any other loader goes
/// straight to the game's check.
///
/// @param loader  The loader.
/// @param budget  How long the caller may wait (a game budget), or nullptr.
/// @return Nonzero when the loader is ready.
static uint64_t check_ready(void* loader, uint32_t* budget) {
    if (atomic_load_explicit(&g_queued, memory_order_acquire) == 0) {
        return g_real_ready(loader, budget);
    }
    Start* found = nullptr;
    uint32_t generation = 0;
    bool taken = false;
    const int64_t scan_start = g_counting ? wsmod_clock_ticks() : 0;
    uint32_t looked = 0;
    AcquireSRWLockShared(&g_lock);
    for (uint32_t i = g_head; i != g_tail; i++) {
        looked++;
        Start* start = &g_ring[i % RING];
        if (start->loader == loader && atomic_load_explicit(&start->state, memory_order_acquire) != DONE) {
            found = start;
            generation = atomic_load_explicit(&start->generation, memory_order_relaxed);
            if (budget && *budget != 0) {
                uint32_t waiting = WAITING;
                taken = atomic_compare_exchange_strong(&start->state, &waiting, RUNNING);
            }
            break;
        }
    }
    ReleaseSRWLockShared(&g_lock);
    if (g_counting) {
        atomic_fetch_add_explicit(&g_scans, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&g_scanned, looked, memory_order_relaxed);
        atomic_fetch_add_explicit(&g_scan_ticks, wsmod_clock_ticks() - scan_start, memory_order_relaxed);
    }
    if (!found) {
        return g_real_ready(loader, budget);
    }
    if (!budget || *budget == 0) {
        atomic_fetch_add_explicit(&g_not_ready, 1, memory_order_relaxed);
        return 0;
    }
    if (taken) {
        run(found, false); // ours until DONE: our thread does not move g_head past a start before it is DONE
    }
    else {
        // our thread is running it: the game's own start never ran inside a check, so the wait keeps to the budget
        const int64_t wait_start = wsmod_clock_ticks();
        bool gave_up = false;
        uint32_t round = 0;
        while (atomic_load_explicit(&found->state, memory_order_acquire) != DONE &&
            atomic_load_explicit(&found->generation, memory_order_relaxed) == generation) {
            if (g_budget_left(budget) == 0) {
                gave_up = true;
                break;
            }
            wsmod_spin_wait(&round, 0); // a start takes a while: yield at once
        }
        if (g_counting) {
            const int64_t waited = wsmod_clock_ticks() - wait_start;
            atomic_fetch_add_explicit(&g_reader_waits, 1, memory_order_relaxed);
            atomic_fetch_add_explicit(&g_reader_wait_ticks, waited, memory_order_relaxed);
            wsmod_atomics_raise_i64(&g_reader_wait_max_ticks, waited);
            if (gave_up) {
                atomic_fetch_add_explicit(&g_reader_gave_up, 1, memory_order_relaxed);
            }
        }
        if (gave_up) {
            return 0;
        }
    }
    return g_real_ready(loader, budget);
}

/// Replacement for the loader's readiness check: check_ready, timed on the main thread when counting.
///
/// @param loader  The loader.
/// @param budget  How long the caller may wait (a game budget), or nullptr.
/// @return Nonzero when the loader is ready.
static uint64_t ready_detour(void* loader, uint32_t* budget) {
    if (!g_counting || GetCurrentThreadId() != g_main_thread) {
        return check_ready(loader, budget);
    }
    const bool may_wait = budget && *budget != 0; // (read first: a used-up budget is set to 0)
    const int64_t start = wsmod_clock_ticks();
    const uint64_t ready = check_ready(loader, budget);
    add_main_cost(may_wait ? &g_main_waiting_checks : &g_main_checks, start);
    return ready;
}

/// Logs the counts since the last call and takes them back to 0.
void wsmod_load_starts_log_counts() {
    const uint32_t ran = atomic_exchange(&g_ran_by_us, 0);
    const uint32_t by_reader = atomic_exchange(&g_ran_by_reader, 0);
    wsmod_log("texture_jobs: in 10 s, %u load starts handed to our thread (%u run there, %u by a check that could "
              "wait, %u let go of before they ran; %.1f ms running them); %u run in place; %u \"not ready\" answers "
              "for a queued loader; waited in the queue %.2f ms on average, %.1f ms at most, at most %u queued%s",
              atomic_exchange(&g_handed, 0), ran, by_reader, atomic_exchange(&g_skipped, 0),
              wsmod_clock_ms(atomic_exchange(&g_run_ticks, 0)), atomic_exchange(&g_inline, 0),
              atomic_exchange(&g_not_ready, 0), ran ? wsmod_clock_ms(atomic_exchange(&g_wait_ticks, 0)) / ran : 0.0,
              wsmod_clock_ms(atomic_exchange(&g_wait_max_ticks, 0)), atomic_exchange(&g_queue_max, 0),
              atomic_load(&g_off) ? "; OFF (wsmod\\texture_starts_off)" : "");
    // each taken once, before the call: the order a call's arguments are evaluated in is not fixed
    const uint32_t scans = atomic_exchange(&g_scans, 0);
    const uint64_t scanned = atomic_exchange(&g_scanned, 0);
    const double scan_ms = wsmod_clock_ms(atomic_exchange(&g_scan_ticks, 0));
    const uint32_t waits = atomic_exchange(&g_reader_waits, 0);
    wsmod_log("texture_jobs: in 10 s, %u readiness checks looked through the queued starts (%.1f entries each, %.2f "
              "ms in all, %.2f us each); %u waited for WSMod's thread's start of their loader (%.2f ms in all, %.2f ms "
              "at most, %u gave up at their budget)", scans, scans ? (double)scanned / scans : 0.0, scan_ms,
              scans ? 1000.0 * scan_ms / scans : 0.0, waits,
              wsmod_clock_ms(atomic_exchange(&g_reader_wait_ticks, 0)),
              wsmod_clock_ms(atomic_exchange(&g_reader_wait_max_ticks, 0)), atomic_exchange(&g_reader_gave_up, 0));
    wsmod_log("texture_jobs: in 10 s, header reads: %u at once on WSMod's thread, %u at once on other threads but the "
              "main one; %u loads parked over the game's limit, %u parked loads begun off the main thread",
              atomic_exchange(&g_reads_ours, 0), atomic_exchange(&g_reads_elsewhere, 0),
              atomic_exchange(&g_parked, 0), atomic_exchange(&g_late_elsewhere, 0));
    log_main_cost(&g_main_late_reads, "parked loads begun");
    log_main_cost(&g_main_reads, "loads begun at once");
    log_main_cost(&g_main_checks, "readiness checks that may not wait (parked loads begun included)");
    log_main_cost(&g_main_waiting_checks, "readiness checks that may wait");
}

/// Looks at the off switch (at most once a second). Not under g_lock: the main thread takes that for every start, and
/// looking for a file may be slow.
static void look_at_switch() {
    if (!wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        return;
    }
    atomic_store(&g_off, g_off_switch.on);
    wsmod_log("texture_jobs: load starts %s", g_off_switch.on
                                                  ? "back on the caller's thread (wsmod\\texture_starts_off is there)"
                                                  : "on WSMod's thread again");
}

/// Our thread: takes the oldest start, runs it unless a check already took it (then waits for that to finish), drops
/// its copy of the name and its reference, and moves on. Wakes at least once a second to look at the off switch.
///
/// @param unused  Nothing.
/// @return Never.
static DWORD WINAPI starter(void* unused) {
    (void)unused;
    g_on_our_thread = true;
    for (;;) {
        look_at_switch();
        AcquireSRWLockExclusive(&g_lock);
        if (g_head == g_tail) {
            SleepConditionVariableSRW(&g_added, &g_lock, 1000, 0);
        }
        if (g_head == g_tail) {
            ReleaseSRWLockExclusive(&g_lock);
            continue;
        }
        Start* start = &g_ring[g_head % RING];
        ReleaseSRWLockExclusive(&g_lock);

        uint32_t waiting = WAITING;
        if (atomic_compare_exchange_strong(&start->state, &waiting, RUNNING)) {
            const int64_t before = wsmod_clock_ticks();
            const int64_t waited = before - start->queued_at;
            atomic_fetch_add_explicit(&g_wait_ticks, waited, memory_order_relaxed);
            wsmod_atomics_raise_i64(&g_wait_max_ticks, waited);
            run(start, true);
        }
        else {
            uint32_t round = 0;
            while (atomic_load_explicit(&start->state, memory_order_acquire) != DONE) {
                wsmod_spin_wait(&round, 0); // a start takes a while: yield at once
            }
        }
        free(start->name);
        start->name = nullptr;
        call_slot(start->loader, 1);

        AcquireSRWLockExclusive(&g_lock);
        g_head++;
        atomic_fetch_sub_explicit(&g_queued, 1, memory_order_release);
        ReleaseSRWLockExclusive(&g_lock);
    }
    return 0;
}

/// Checks the bytes at both functions' starts.
bool wsmod_load_starts_known() {
    return wsmod_game_image_matches(START_RVA, START_BYTES, sizeof START_BYTES) &&
        wsmod_game_image_matches(READY_RVA, READY_BYTES, sizeof READY_BYTES);
}

/// Keeps the budget helper and the counting flag, reads the off switch, starts our thread, then hooks the readiness
/// check and the start as one.
bool wsmod_load_starts_install(WSModGameBudgetLeft* budget_left, const bool counting) {
    g_budget_left = budget_left;
    g_counting = counting;
    g_main_thread = GetCurrentThreadId(); // features are applied at the game's entry point
    if (!wsmod_file_switch_init(&g_off_switch, "wsmod\\texture_starts_off", 1000)) {
        wsmod_log("texture_jobs: no off switch for the load starts (the path could not be made)");
    }
    else if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        atomic_store(&g_off, g_off_switch.on);
    }
    const HANDLE thread = CreateThread(nullptr, 0, starter, nullptr, 0, nullptr);
    if (thread == nullptr) {
        wsmod_log("texture_jobs: no thread for the load starts (error %lu)", GetLastError());
        return false;
    }
    CloseHandle(thread);
    // together: a queued start must never meet the game's own check
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, READY_RVA, (void*)ready_detour, (void**)&g_real_ready);
    wsmod_hook_list_add(&hooks, START_RVA, (void*)start_detour, (void**)&g_real_start);
    if (!wsmod_hook_list_install(&hooks, "texture_jobs")) {
        wsmod_log("texture_jobs: a load start hook failed, the starts stay on the caller's thread");
        return false;
    }
    if (atomic_load(&g_off)) {
        wsmod_log("texture_jobs: load starts on the caller's thread for now (wsmod\\texture_starts_off is there)");
    }
    return true;
}
