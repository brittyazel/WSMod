// early_poses - a frame's batch of poses evaluated ahead on a pool of threads, which nobody waits for as a whole
//
// The main thread starts a batch with a list of models (and a reference on each) and goes on with the frame. The pool
// threads claim the models in the list's order and evaluate the poses the game's lookup would evaluate (its own test,
// wsmod_game_model_lookup_would_evaluate); the others are skipped, and a lookup of one does what it always does. A
// thread that needs one of the models (the game's bone lookup or pose update) claims it first: if no pool thread has
// started it, the game evaluates it there as it would have without this; if one is evaluating it, the thread waits
// for that one model; if it is done, the thread finds the pose current. Before the game changes the models in ways
// that would race with an evaluation (the world update's first group job), wsmod_early_poses_finish evaluates what is
// left there and waits for the rest.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_EARLY_POSES_H
#define WSMOD_PARALLEL_POSES_EARLY_POSES_H

#include "game_model.h"

#include <stddef.h>
#include <stdint.h>

/// The most models in a batch.
#define WSMOD_EARLY_POSES_MAX_MODELS 512

/// What a claim found.
typedef enum {
    WSMOD_EARLY_NOT_HELD, ///< Not in the open batch (or no batch is open): the game does as it always does.
    WSMOD_EARLY_READY, ///< Evaluated ahead, done before it was asked for.
    WSMOD_EARLY_WAITED, ///< Being evaluated ahead when asked for: waited for it, now done.
    WSMOD_EARLY_LEFT, ///< In the batch, but no thread had started it: left to the game (now or by an earlier claim).
    WSMOD_EARLY_NOT_NEEDED, ///< In the batch, but the lookup would not have evaluated it when a thread looked: skipped.
} WSModEarlyClaim;

/// How many values WSModEarlyClaim has.
#define WSMOD_EARLY_CLAIMS 5

/// What the batches did since the last wsmod_early_poses_take_counts.
typedef struct {
    uint64_t models; ///< In the batches.
    uint64_t by_pool; ///< Evaluated by the pool's threads,
    uint64_t by_helpers; ///< by threads finishing a batch,
    uint64_t left; ///< left to the game,
    uint64_t not_needed; ///< and skipped as the game's lookup would not have evaluated them.
    int64_t batch_ticks; ///< From each start to its last model settled.
    int64_t pool_ticks; ///< The pool threads' time in their shares, together.
    uint64_t waits; ///< Claims that waited for a model being evaluated,
    int64_t wait_ticks; ///< and how long, together.
    uint64_t finishes_open; ///< Finishes that found something unsettled,
    int64_t finish_ticks; ///< and how long they took, together.
} WSModEarlyCounts;

/// Call once to start the pool.
///
/// @param threads  How many threads evaluate.
/// @param pose     The game's pose update (its original code, not a hook's detour).
/// @return False if the pool could not be made (nothing is ever evaluated ahead then).
[[nodiscard]] bool wsmod_early_poses_init(uint32_t threads, PoseUpdate* pose);

/// Call on the main thread to start a batch, after wsmod_early_poses_end. The batch takes over one reference on each
/// model, which wsmod_early_poses_end gives back.
///
/// @param models  The models, in the order the pool threads take them; each in the world's current scene (a reference
///                keeps a model alive, not its scene) and with no parent pose.
/// @param count   How many; at most WSMOD_EARLY_POSES_MAX_MODELS (the rest are released at once).
void wsmod_early_poses_start(uint8_t* const* models, size_t count);

/// Call from any thread, before it touches a model's pose, unless wsmod_early_poses_evaluating() says it is
/// evaluating one: see WSModEarlyClaim. Cheap when no batch is open.
///
/// @param model  The model.
/// @return What it found.
[[nodiscard]] WSModEarlyClaim wsmod_early_poses_claim(const uint8_t* model);

/// Call from any thread to have the open batch settled before going on: evaluates the models nobody has started, then
/// waits for the ones being evaluated, then closes the batch. Does nothing when no batch is open.
///
/// @return True if this call closed the batch (false if none was open, or another thread closed it first).
bool wsmod_early_poses_finish();

/// Call on the main thread to finish the batch, wait for the pool's threads and give the references back. Does nothing
/// when no batch was started since the last call, or when a release it makes comes back to it.
///
/// @return How many references it gave back.
size_t wsmod_early_poses_end();

/// Call to ask whether this thread is evaluating a pose for a batch (its calls into the game need no claim).
///
/// @return Whether it is.
[[nodiscard]] bool wsmod_early_poses_evaluating();

/// Call to read the counts and start them again from zero.
///
/// @param out  Receives them.
void wsmod_early_poses_take_counts(WSModEarlyCounts* out);

#endif
