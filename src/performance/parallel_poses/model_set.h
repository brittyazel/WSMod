// model_set - a fixed-size set of model pointers, each with a number (an index into a list kept beside it). Pure C
// (host-testable).
//
// Open addressing with a mark per slot, so emptying it is one increment. Filled on one thread; other threads may look
// things up only while nobody adds or empties (it is filled before it is shared out, then only read).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_MODEL_SET_H
#define WSMOD_PARALLEL_POSES_MODEL_SET_H

#include <stddef.h>
#include <stdint.h>

/// Slots in a set: a power of two, at least twice the models put in one so the probes stay short.
#define WSMOD_MODEL_SET_SLOTS 2048

/// A set. Zero it (a static one is) before the first use.
typedef struct {
    const void* keys[WSMOD_MODEL_SET_SLOTS];
    uint32_t values[WSMOD_MODEL_SET_SLOTS];
    uint32_t marks[WSMOD_MODEL_SET_SLOTS]; ///< A slot is in use while its mark is the set's.
    uint32_t mark; ///< 0 in a zeroed set: wsmod_model_set_clear makes it 1 or more.
    size_t count;
} WSModModelSet;

/// Call to empty a set (and before its first use).
///
/// @param set  The set.
void wsmod_model_set_clear(WSModModelSet* set);

/// Call to add a model with its number, unless it is there already.
///
/// @param set    The set.
/// @param key    The model; not nullptr.
/// @param value  Its number.
/// @return True if it was added; false if it was there already (its number unchanged) or the set is full.
[[nodiscard]] bool wsmod_model_set_add(WSModModelSet* set, const void* key, uint32_t value);

/// Call to look a model up.
///
/// @param set    The set.
/// @param key    The model.
/// @param value  Receives its number if it is there. May be nullptr.
/// @return Whether it is there.
[[nodiscard]] bool wsmod_model_set_find(const WSModModelSet* set, const void* key, uint32_t* value);

#endif
