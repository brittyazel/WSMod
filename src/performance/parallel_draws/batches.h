// batches - the render queue's batches, noted while the runner runs instead of drawn, and drawn when asked
//
// The render queue's runner (FUN_1407c2170, build 16042) groups consecutive items with the same handler into batches
// and calls the handler's draw once for each. This hooks the draws of the six handlers seen in the recorded passes:
// between wsmod_batches_note_begin and wsmod_batches_note_end, on that thread, each batch is only noted, with a copy of
// its items (the runner reuses their array). A draw is given the batch before it (its `previous`) to skip what that has
// set.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_BATCHES_H
#define WSMOD_PARALLEL_DRAWS_BATCHES_H

#include "../../platform/hook.h"

#include <stddef.h>
#include <stdint.h>

/// The kinds of batch that are told apart: which handler's draw it is. The others are 1 to 3.
typedef enum {
    WSMOD_BATCH_MODELS = 0,
    WSMOD_BATCH_EFFECT = 4, ///< a particle emitter or a ribbon: one item (effect)
    WSMOD_BATCH_BUILDING = 5, ///< the game's "interiors"
} WSModBatchKind;

/// One batch that the runner asked a handler to draw.
typedef struct {
    size_t kind; ///< Which handler's draw (WSModBatchKind).
    void* handler;
    int32_t pass;
    uint32_t mask;
    size_t first_item; ///< Its items: wsmod_batches_items.
    uint64_t count;
    void* previous; ///< The first item of the batch before when it had the same handler, else nullptr.
    bool recordable; ///< For the caller to keep whether it can be recorded; false when noted.
    bool ribbon; ///< The same for whether it is an effect that must be drawn alone (a ribbon that draws something).
    bool draws_nothing; ///< The same for whether it is an effect with nothing to draw.
} WSModBatch;

/// Call once, from the feature's apply, before installing.
///
/// @return False if a handler's draw is not the build this knows.
[[nodiscard]] bool wsmod_batches_known();

/// Call once, from the feature's apply: adds the handlers' draws to the feature's hooks, which it installs as one.
///
/// @param hooks  The feature's hook list.
void wsmod_batches_install(WSModHookList* hooks);

/// Call before noting a pass: a batch of a handler that is not hooked would be drawn at once, inside the runner, ahead
/// of every noted one. The first such handler is logged.
///
/// @param queue  The render queue.
/// @param pass   The pass the runner is asked for.
/// @param mask   The mask it is asked for.
/// @return True if every batch will be noted; false for an unknown handler or a pass outside 0-6.
[[nodiscard]] bool wsmod_batches_handlers_known(const uint8_t* queue, int32_t pass, uint32_t mask);

/// Call to forget the batches noted before and note those this thread's runner draws from now on. (With no memory to
/// note one, those noted so far and all that follow are drawn, in the runner's order.)
void wsmod_batches_note_begin();

/// Call when the runner has returned.
void wsmod_batches_note_end();

/// Call to ask how many batches were noted.
///
/// @return The count.
[[nodiscard]] size_t wsmod_batches_count();

/// Call to ask how many items they have together.
///
/// @return The count.
[[nodiscard]] size_t wsmod_batches_item_count();

/// Call to get a noted batch.
///
/// @param index  Which, from 0, in the runner's order.
/// @return It, until the next wsmod_batches_note_begin.
[[nodiscard]] WSModBatch* wsmod_batches_get(size_t index);

/// Call to get a noted batch's items.
///
/// @param batch  The batch.
/// @return Its `count` items.
[[nodiscard]] void* const* wsmod_batches_items(const WSModBatch* batch);

/// Call to draw a noted batch on the calling thread. It is given its `previous` only when the batch drawn just before
/// on this context is the one the runner drew before it; otherwise it is drawn as the first of its pass and sets
/// everything.
///
/// @param index         Which.
/// @param drawn_before  The one drawn just before on this context, or SIZE_MAX for none.
void wsmod_batches_draw(size_t index, size_t drawn_before);

#endif
