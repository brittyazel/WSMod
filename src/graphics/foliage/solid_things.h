// solid_things - the solid triangles over a square of ground: those of the models and buildings the game put there
//
// The game keeps a list of the props over each square. This reads the solid shape of each from the model or building it
// shows, and holds on to that model or building, so that a worker thread can use its triangles for as long as it needs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_SOLID_THINGS_H
#define WSMOD_FOLIAGE_SOLID_THINGS_H

#include "solid_shape.h"

#include <stddef.h>
#include <stdint.h>

/// The solid things over one square. Zero it to start.
typedef struct {
    WSModSolidShape* shapes;
    size_t shape_count;
    size_t shape_room;
    uint8_t** held; ///< The models and buildings they are from.
    size_t held_count;
    size_t held_room;
} WSModSolidThings;

/// Call once at start-up: checks the game's code.
///
/// @return False if it is not the build this knows (logged): the functions below must then not be called.
[[nodiscard]] bool wsmod_solid_things_start();

/// Call on the main thread to note what is solid over a square and loaded, and to hold on to it.
///
/// @param square  The square of ground.
/// @param things  Receives it: zeroed before. It stays without shapes if there are none.
void wsmod_solid_things_note(const uint8_t* square, WSModSolidThings* things);

/// Call on the main thread to let go of them.
///
/// @param things  What wsmod_solid_things_note filled; zeroed afterwards.
void wsmod_solid_things_let_go(WSModSolidThings* things);

#endif
