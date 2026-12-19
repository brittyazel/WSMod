// early_poses.c - a batch of poses evaluated ahead (see early_poses.h)
//
// Each model of a batch has a state, which only ever moves away from PENDING once: to TAKEN by the thread that
// takes it (then to DONE when it evaluated it, or to SKIPPED when the game's lookup would not have), or to LEFT by a
// thread that leaves it to the game. Skipping cannot change what the game sees: the lookup's test can only turn true
// later (the scene's counter only goes forward, and only an evaluation moves the model's), and then the lookup
// evaluates the pose itself. Two batches alternate, so a thread that read the open batch just before it closed still
// reads a whole one: the main thread only refills a batch two starts later, a frame after it closed.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "early_poses.h"

#include "model_set.h"

#include "../../platform/clock.h"
#include "../../platform/log.h"
#include "../../platform/worker_pool.h"

#include <windows.h>

#include <stdatomic.h>

static_assert(WSMOD_EARLY_NOT_NEEDED + 1 == WSMOD_EARLY_CLAIMS,
              "WSMOD_EARLY_CLAIMS must count WSModEarlyClaim's values");

/// Where a model of a batch is.
enum {
    PENDING, ///< Nobody has started it.
    TAKEN, ///< A thread is evaluating it.
    DONE, ///< Evaluated ahead.
    LEFT, ///< Left to the game.
    SKIPPED, ///< Not needed: the lookup would not have evaluated it.
};

typedef struct {
    uint8_t* model;
    atomic_int state;
} Entry;

typedef struct {
    WSModModelSet index; ///< Model to its entry.
    Entry entries[WSMOD_EARLY_POSES_MAX_MODELS];
    size_t count;
    atomic_size_t next; ///< The next entry a thread looks at.
    atomic_size_t settled; ///< Entries DONE, SKIPPED or LEFT; the batch is settled when it reaches count.
    int64_t start_ticks;
    atomic_llong settled_ticks; ///< Set by whoever settles the last entry.
} Batch;

static Batch g_batches[2];
static size_t g_next_batch; ///< Which of the two the next start fills (main thread).
static Batch* _Atomic g_open; ///< The batch threads claim from, or nullptr.
static Batch* g_running; ///< The last batch started, until wsmod_early_poses_end (main thread).

static WSModWorkerPool* g_pool;
static uint32_t g_threads;
static PoseUpdate* g_pose;

static thread_local bool t_evaluating;

// the counts, from any thread
static atomic_ullong g_count_batches;
static atomic_ullong g_count_models;
static atomic_ullong g_count_by_pool;
static atomic_ullong g_count_by_helpers;
static atomic_ullong g_count_left;
static atomic_ullong g_count_not_needed;
static atomic_llong g_count_batch_ticks;
static atomic_llong g_count_pool_ticks;
static atomic_ullong g_count_waits;
static atomic_llong g_count_wait_ticks;
static atomic_ullong g_count_finishes_open;
static atomic_llong g_count_finish_ticks;

/// Counts an entry settled; the one that settles the last entry notes the time.
///
/// @param batch  The entry's batch.
static void settle(Batch* batch) {
    const size_t settled = atomic_fetch_add_explicit(&batch->settled, 1, memory_order_acq_rel) + 1;
    if (settled == batch->count) {
        atomic_store_explicit(&batch->settled_ticks, wsmod_clock_ticks(), memory_order_relaxed);
    }
}

/// Takes the batch's entries nobody has started, in order, and evaluates each pose the game's lookup would evaluate
/// (marking the others SKIPPED). Sets this thread's evaluating flag meanwhile.
///
/// @param batch  The batch.
/// @return How many this thread evaluated.
static uint64_t evaluate_pending(Batch* batch) {
    uint64_t evaluated = 0;
    const bool was_evaluating = t_evaluating;
    t_evaluating = true;
    for (;;) {
        const size_t i = atomic_fetch_add_explicit(&batch->next, 1, memory_order_relaxed);
        if (i >= batch->count) {
            break;
        }
        Entry* entry = &batch->entries[i];
        int expected = PENDING;
        if (!atomic_compare_exchange_strong_explicit(&entry->state, &expected, TAKEN, memory_order_acq_rel,
                                                     memory_order_acquire)) {
            continue; // left to the game already
        }
        if (!wsmod_game_model_lookup_would_evaluate(entry->model)) {
            atomic_store_explicit(&entry->state, SKIPPED, memory_order_release);
            settle(batch);
            atomic_fetch_add_explicit(&g_count_not_needed, 1, memory_order_relaxed);
            continue;
        }
        (void)g_pose(entry->model, WSMOD_POSE_LOOKUP_FLAGS);
        atomic_store_explicit(&entry->state, DONE, memory_order_release);
        settle(batch);
        evaluated++;
    }
    t_evaluating = was_evaluating;
    return evaluated;
}

/// A pool thread's share: as many entries as it can take, with its count and time added to the counts.
///
/// @param index    The pool thread's index (unused).
/// @param context  The batch.
static void evaluate_share([[maybe_unused]] const size_t index, void* context) {
    Batch* batch = context;
    const int64_t start = wsmod_clock_ticks();
    const uint64_t evaluated = evaluate_pending(batch);
    atomic_fetch_add_explicit(&g_count_by_pool, evaluated, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_count_pool_ticks, wsmod_clock_ticks() - start, memory_order_relaxed);
}

/// Creates the worker pool and keeps the pose update to call; fails if the pool started no thread.
bool wsmod_early_poses_init(const uint32_t threads, PoseUpdate* pose) {
    g_pose = pose;
    g_pool = wsmod_worker_pool_create(threads, "parallel_poses");
    if (!g_pool) {
        return false;
    }
    g_threads = (uint32_t)wsmod_worker_pool_threads(g_pool);
    if (g_threads == 0) {
        wsmod_log("parallel_poses: no thread could be started");
        return false;
    }
    return true;
}

/// Fills the batch the start before last used: indexes each model in its set, releases those that do not fit or
/// are listed twice, then opens the batch and starts every pool thread on evaluate_share.
void wsmod_early_poses_start(uint8_t* const* models, const size_t count) {
    Batch* batch = &g_batches[g_next_batch];
    g_next_batch ^= 1;
    wsmod_model_set_clear(&batch->index);
    size_t kept = 0;
    for (size_t i = 0; i < count; i++) {
        uint8_t* model = models[i];
        if (kept == WSMOD_EARLY_POSES_MAX_MODELS || !wsmod_model_set_add(&batch->index, model, (uint32_t)kept)) {
            wsmod_game_model_release(model); // no room, or listed twice (the list's reference given back)
            continue;
        }
        batch->entries[kept].model = model;
        atomic_store_explicit(&batch->entries[kept].state, PENDING, memory_order_relaxed);
        kept++;
    }
    batch->count = kept;
    atomic_store_explicit(&batch->next, 0, memory_order_relaxed);
    atomic_store_explicit(&batch->settled, 0, memory_order_relaxed);
    batch->start_ticks = wsmod_clock_ticks();
    atomic_store_explicit(&batch->settled_ticks, batch->start_ticks, memory_order_relaxed);
    g_running = batch;
    atomic_fetch_add_explicit(&g_count_batches, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_count_models, kept, memory_order_relaxed);
    if (kept == 0) {
        return;
    }
    atomic_store_explicit(&g_open, batch, memory_order_release); // everything above is written before it is shared
    (void)wsmod_worker_pool_start(g_pool, g_threads, evaluate_share, batch);
}

/// Moves the model's entry from PENDING to LEFT when nobody has started it; otherwise reports its state, spinning
/// (then yielding) while a thread holds it TAKEN.
WSModEarlyClaim wsmod_early_poses_claim(const uint8_t* model) {
    Batch* batch = atomic_load_explicit(&g_open, memory_order_acquire);
    uint32_t index;
    if (!batch || !wsmod_model_set_find(&batch->index, model, &index) || index >= batch->count) {
        return WSMOD_EARLY_NOT_HELD;
    }
    Entry* entry = &batch->entries[index];
    int state = PENDING;
    if (atomic_compare_exchange_strong_explicit(&entry->state, &state, LEFT, memory_order_acq_rel,
                                                memory_order_acquire)) {
        settle(batch);
        atomic_fetch_add_explicit(&g_count_left, 1, memory_order_relaxed);
        return WSMOD_EARLY_LEFT;
    }
    if (state == DONE) {
        return WSMOD_EARLY_READY;
    }
    if (state == LEFT) {
        return WSMOD_EARLY_LEFT;
    }
    if (state == SKIPPED) {
        return WSMOD_EARLY_NOT_NEEDED;
    }
    // TAKEN: one model, a few microseconds
    const int64_t start = wsmod_clock_ticks();
    uint32_t spins = 0;
    while ((state = atomic_load_explicit(&entry->state, memory_order_acquire)) == TAKEN) {
        if (++spins < 4096) {
            YieldProcessor();
        }
        else {
            SwitchToThread();
        }
    }
    atomic_fetch_add_explicit(&g_count_waits, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_count_wait_ticks, wsmod_clock_ticks() - start, memory_order_relaxed);
    return state == SKIPPED ? WSMOD_EARLY_NOT_NEEDED : WSMOD_EARLY_WAITED;
}

/// Evaluates the pending entries on this thread, spins (then yields) until every entry is settled, and closes the
/// batch with a compare-exchange, so only one caller gets true.
bool wsmod_early_poses_finish() {
    Batch* batch = atomic_load_explicit(&g_open, memory_order_acquire);
    if (!batch) {
        return false;
    }
    if (atomic_load_explicit(&batch->settled, memory_order_acquire) < batch->count) {
        const int64_t start = wsmod_clock_ticks();
        atomic_fetch_add_explicit(&g_count_by_helpers, evaluate_pending(batch), memory_order_relaxed);
        uint32_t spins = 0;
        while (atomic_load_explicit(&batch->settled, memory_order_acquire) < batch->count) {
            if (++spins < 4096) {
                YieldProcessor();
            }
            else {
                SwitchToThread();
            }
        }
        atomic_fetch_add_explicit(&g_count_finishes_open, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&g_count_finish_ticks, wsmod_clock_ticks() - start, memory_order_relaxed);
    }
    // several threads may finish at once: only the one that closes the batch says so
    Batch* expected = batch;
    return atomic_compare_exchange_strong_explicit(&g_open, &expected, nullptr, memory_order_acq_rel,
                                                   memory_order_relaxed);
}

/// Finishes the running batch, waits for the pool's threads, adds the batch's time to the counts and releases each
/// model's reference.
void wsmod_early_poses_end() {
    Batch* batch = g_running;
    if (!batch) {
        return;
    }
    (void)wsmod_early_poses_finish();
    if (batch->count) {
        wsmod_worker_pool_finish(g_pool);
    }
    const int64_t took = atomic_load_explicit(&batch->settled_ticks, memory_order_relaxed) - batch->start_ticks;
    atomic_fetch_add_explicit(&g_count_batch_ticks, took, memory_order_relaxed);
    for (size_t i = 0; i < batch->count; i++) {
        wsmod_game_model_release(batch->entries[i].model);
    }
    batch->count = 0;
    g_running = nullptr;
}

/// Reads this thread's flag, which evaluate_pending sets while it runs.
bool wsmod_early_poses_evaluating() {
    return t_evaluating;
}

/// Swaps each count for zero.
void wsmod_early_poses_take_counts(WSModEarlyCounts* out) {
    out->batches = atomic_exchange_explicit(&g_count_batches, 0, memory_order_relaxed);
    out->models = atomic_exchange_explicit(&g_count_models, 0, memory_order_relaxed);
    out->by_pool = atomic_exchange_explicit(&g_count_by_pool, 0, memory_order_relaxed);
    out->by_helpers = atomic_exchange_explicit(&g_count_by_helpers, 0, memory_order_relaxed);
    out->left = atomic_exchange_explicit(&g_count_left, 0, memory_order_relaxed);
    out->not_needed = atomic_exchange_explicit(&g_count_not_needed, 0, memory_order_relaxed);
    out->batch_ticks = atomic_exchange_explicit(&g_count_batch_ticks, 0, memory_order_relaxed);
    out->pool_ticks = atomic_exchange_explicit(&g_count_pool_ticks, 0, memory_order_relaxed);
    out->waits = atomic_exchange_explicit(&g_count_waits, 0, memory_order_relaxed);
    out->wait_ticks = atomic_exchange_explicit(&g_count_wait_ticks, 0, memory_order_relaxed);
    out->finishes_open = atomic_exchange_explicit(&g_count_finishes_open, 0, memory_order_relaxed);
    out->finish_ticks = atomic_exchange_explicit(&g_count_finish_ticks, 0, memory_order_relaxed);
}
