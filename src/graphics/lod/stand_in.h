// stand_in - which objects are drawn as pictures, and which picture each is
//
// A model is drawn as a flat picture that stands upright and faces the camera. There is one of its kind from each
// of WSMOD_PICTURE_SIDES sides, and the one nearest to how it is seen is taken. While the game's own model is there the
// picture is not. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_STAND_IN_H
#define WSMOD_LOD_STAND_IN_H

#include "lod_sizes.h"
#include "placed_models.h"

#include "../../platform/game/object_solid.h"

#include <stddef.h>
#include <stdint.h>

/// How far a kind of model reaches (WSModModelShape).
typedef struct {
    float low;
    float high;
    float wide;
} WSModModelReach;

/// An object in the world.
typedef struct {
    WSModBody body; ///< The room it takes.
    float foot[3]; ///< Where its picture's lower edge has its middle.
    float height; ///< How high its picture is, in metres...
    float half; ///< ...and half how wide.
    float east[2]; ///< Its model's first and third axis along the ground: how far each points east and south.
    float south[2];
    float tint[3];
    float faces_up; ///< Its type's.
    uint32_t kind;
} WSModStandIn;

/// One that is drawn, as lod.hlsl reads it.
typedef struct {
    float foot[3]; ///< Relative to the middle.
    float height;
    float half;
    float picture; ///< Its number among all kinds' pictures.
    float opacity;
    float faces_up;
    float tint[3];
    float unused;
} WSModStandInDrawn;
static_assert(sizeof(WSModStandInDrawn) == WSMOD_STAND_IN_ROWS * 4 * sizeof(float));

/// Tells whether a box is hidden behind something.
///
/// @param scene  The scene that is seen.
/// @param min    The box's smallest corner, in the world.
/// @param max    Its largest.
/// @return True if nothing of it can show.
typedef bool WSModStandInHidden(const uint8_t* scene, const float min[3], const float max[3]);

/// How models are seen.
typedef struct {
    float middle[3]; ///< What places are relative to.
    float eye[3]; ///< The camera, relative to the middle.
    float to_clip[4][4]; ///< From a place relative to the middle to the screen.
    float far_m; ///< No model further than this from the middle, along the ground, is drawn.
    WSModObjectSolid* solid; ///< Tells how solid the game draws an object itself.
    WSModStandInHidden* hidden;
    const uint8_t* scene; ///< Handed to it.
    const bool* ready; ///< For each kind whether it has its pictures.
} WSModStandInView;

/// Call to put an object into the world.
///
/// @param place  Where it stands.
/// @param reach  Its kind's.
/// @param kind   Its kind.
/// @return The object.
[[nodiscard]] WSModStandIn wsmod_stand_in_at(const WSModModelPlace* place, const WSModModelReach* reach, uint32_t kind);

/// Call to choose from some objects those that are drawn.
///
/// @param view     How they are seen.
/// @param objects  The objects.
/// @param count    How many.
/// @param drawn    Receives those that are.
/// @param room     For how many there is room.
/// @return How many were written.
[[nodiscard]] size_t wsmod_choose_stand_ins(const WSModStandInView* view, const WSModStandIn* objects, size_t count,
                                            WSModStandInDrawn* drawn, size_t room);

#endif
