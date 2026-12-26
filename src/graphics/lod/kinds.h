// kinds - the kinds of models around, from the game's files to the graphics card
//
// On the thread that reads the map's squares (game/map_squares) each object announces its model, those that are new are
// read together with the helpers (models_ahead), and each asks for its kind. Then the helpers read the textures and
// make the simple shapes (model_kind). The thread that renders puts a kind on the graphics card, for a share of each
// frame (model_pictures, simple_shapes). A kind that no object has any more makes room for another (kind_list).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_KINDS_H
#define WSMOD_LOD_KINDS_H

#include "kind_list.h"
#include "placed_models.h"

#include <stdint.h>

/// Call on the thread that reads the map's squares, for each object of a square before any is asked for: models that
/// are new can be read together then (models_ahead).
///
/// @param name   Its model's file.
/// @param place  Where it stands.
void wsmod_kind_announce(const uint16_t* name, const WSModModelPlace* place);

/// Call on the thread that reads the map's squares, for each object.
///
/// @param name   Its model's file.
/// @param place  Where it stands.
/// @param reach  Receives how far its model reaches.
/// @return Its kind, which the object has from now on: give it to wsmod_kind_leave. WSMOD_NO_KIND: it has no stand-in.
[[nodiscard]] uint32_t wsmod_kind_for(const uint16_t* name, const WSModModelPlace* place, WSModModelReach* reach);

/// Call on any thread when an object is gone.
///
/// @param kind  Its kind.
void wsmod_kind_leave(uint32_t kind);

/// Call on any of the threads that read, several at once, to go on with one kind.
///
/// @return False if there was nothing to do.
bool wsmod_kinds_go_on();

/// Call when there is nothing to do for now.
void wsmod_kinds_rest();

/// Call once a frame on the thread that renders, between the game's passes: puts kinds on the graphics card.
///
/// @param pixels_a_metre  How many pixels high a metre is at the view distance, by which it is chosen how fine
///                        stand-ins are that are read from now on; 0: not known, as before.
void wsmod_kinds_frame(float pixels_a_metre);

/// Call to learn whether there are kinds of objects around that are still to come.
///
/// @return True if so.
[[nodiscard]] bool wsmod_kinds_loading();

/// Call on the thread that renders to learn which kinds can be drawn.
///
/// @return For each whether it can.
[[nodiscard]] const bool* wsmod_kinds_ready();

/// Call on the thread that renders to learn whether there is something to draw of some objects, or never will be.
///
/// @param objects  The objects.
/// @param count    How many.
/// @return False if a kind of theirs is still to be put on the graphics card.
[[nodiscard]] bool wsmod_kinds_finished(const WSModStandIn* objects, size_t count);

/// Call on the thread that renders when nothing can be put on the graphics card any more: no more is made.
void wsmod_kinds_stop();

#endif
