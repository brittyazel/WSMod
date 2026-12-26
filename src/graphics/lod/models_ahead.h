// models_ahead - reads the models of a square on all threads at once
//
// Which form an object's stand-in has can only be told once its model is read, and to open a file takes the game some
// milliseconds. One thread that read a square's models one after the other was at it for as long as a world loads,
// while the helpers waited. So it says first which models it will ask for, reads them together with the helpers, and
// then goes through the square's objects.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_MODELS_AHEAD_H
#define WSMOD_LOD_MODELS_AHEAD_H

#include "kind_list.h"
#include "model_kind.h"
#include "placed_models.h"

#include <stdint.h>

/// Call on the thread that reads the map for an object whose model is not known.
///
/// @param name   Its model's file.
/// @param place  The object.
/// @param least  With a smaller radius it has no stand-in, in metres; 0: whatever it has.
void wsmod_models_want(const uint16_t* name, const WSModModelPlace* place, float least);

/// Call on that thread to have all that are wanted read, by it and by whoever helps. Returns when they are.
void wsmod_models_read_wanted();

/// Call on any thread to read one of them.
///
/// @return False if there is none left to begin with.
bool wsmod_models_read_one();

/// Call on the thread that reads the map to get a model: one that was read ahead, or else it is read now.
///
/// @param name   Its file.
/// @param place  An object that is one.
/// @param least  As above.
/// @param facts  Receives what is known of it. If there is nothing to draw of it, its reach says so.
/// @return It, to give to wsmod_model_kind_free; or nullptr: it cannot be read, or the object is too small.
[[nodiscard]] WSModModelKind* wsmod_models_take(const uint16_t* name, const WSModModelPlace* place, float least,
                                                WSModKindFacts* facts);

/// Call on that thread once it is done with the square.
void wsmod_models_forget();

#endif
