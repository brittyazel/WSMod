// model_layout - where a model of the game has what (build 16042)
//
// What more than one part of WSMod reads of a model; what only one does is there.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_MODEL_LAYOUT_H
#define WSMOD_GAME_MODEL_LAYOUT_H

#include "../../utils/fields.h"

#include <stddef.h>
#include <stdint.h>

/// Its data, from its file (a pointer; nullptr until it is loaded).
constexpr size_t WSMOD_MODEL_DATA = 0x40;
/// The model it is attached to (a pointer; nullptr for a body): a weapon's is who holds it, a rider's the mount.
constexpr size_t WSMOD_MODEL_PARENT = 0x4c0;
/// Its matrix to the world: four rows of four floats, its three axes and then its place. That of a model that is
/// attached to another is counted from there: a rider's place is 0, 0, 0 (wsmod_model_body finds what has one).
constexpr size_t WSMOD_MODEL_MATRIX = 0x50;
/// The place (three floats). A character's box is loose: its middle moves by over a metre while it stands still.
constexpr size_t WSMOD_MODEL_PLACE = WSMOD_MODEL_MATRIX + 3 * 4 * sizeof(float);

/// Where the data has its geometry, and that how many points there are.
constexpr size_t WSMOD_MODEL_DATA_GEOMETRY = 0x258;
constexpr size_t WSMOD_MODEL_POINT_COUNT = 0x18;

/// FUN_1403283c0: the models' draw, which the vtable of their handler has.
constexpr uint32_t WSMOD_MODEL_DRAW_RVA = 0x3283c0;

/// Call to find the body a model is part of, whose matrix leads to the world: the mount for its rider.
///
/// @param model  The model.
/// @return What it is attached to in the end; the model itself if to nothing.
[[nodiscard]] static inline const uint8_t* wsmod_model_body(const uint8_t* model) {
    static constexpr int DEEPEST = 8; // how far up it is followed (2 is the most seen)
    for (int depth = 0; depth < DEEPEST; depth++) {
        const uint8_t* parent = wsmod_pointer_at(model + WSMOD_MODEL_PARENT);
        if (!parent) {
            break;
        }
        model = parent;
    }
    return model;
}

#endif
