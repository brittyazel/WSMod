// tree_view - which trees are drawn as pictures, and which picture each is
//
// A tree is drawn as a flat picture that stands upright and faces the camera. There is one of its kind from each
// of WSMOD_TREE_SIDES sides, and the one nearest to how it is seen is taken. While the game's own tree is there the
// picture is not. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_TREE_VIEW_H
#define WSMOD_DISTANCE_RENDER_TREE_VIEW_H

#include "object_arrival.h"
#include "tree_places.h"
#include "tree_sizes.h"

#include <stddef.h>
#include <stdint.h>

/// How far a kind of tree reaches (WSModTreeShape).
typedef struct {
    float low;
    float high;
    float wide;
} WSModTreeReach;

/// A tree in the world.
typedef struct {
    WSModBody body; ///< The room it takes.
    float foot[3]; ///< Where its picture's lower edge has its middle.
    float height; ///< How high its picture is, in metres...
    float half; ///< ...and half how wide.
    float east[2]; ///< Its model's first and third axis along the ground: how far each points east and south.
    float south[2];
    float tint[3];
    uint32_t kind;
} WSModTree;

/// A tree that is drawn, as distance_render.hlsl reads it.
typedef struct {
    float foot[3]; ///< Relative to the middle.
    float height;
    float half;
    float picture; ///< Its number among all kinds' pictures.
    float opacity;
    float unused;
    float tint[3];
    float unused_too;
} WSModTreeDrawn;
static_assert(sizeof(WSModTreeDrawn) == WSMOD_TREE_DRAWN_ROWS * 4 * sizeof(float));

/// Tells how solid the game draws what takes a room.
///
/// @param body  The room.
/// @return From 0, not at all, to 1.
typedef float WSModTreeSolid(const WSModBody* body);

/// How trees are seen.
typedef struct {
    float middle[3]; ///< What places are relative to.
    float eye[3]; ///< The camera, relative to the middle.
    float to_clip[4][4]; ///< From a place relative to the middle to the screen.
    float far_m; ///< No tree further than this from the middle, along the ground, is drawn.
    WSModTreeSolid* solid;
    const bool* ready; ///< For each kind whether it has its pictures.
} WSModTreeView;

/// Call to put a tree into the world.
///
/// @param place  Where it stands.
/// @param reach  Its kind's.
/// @param kind   Its kind.
/// @return The tree.
[[nodiscard]] WSModTree wsmod_tree_at(const WSModTreePlace* place, const WSModTreeReach* reach, uint32_t kind);

/// Call to choose from some trees those that are drawn.
///
/// @param view   How they are seen.
/// @param trees  The trees.
/// @param count  How many.
/// @param drawn  Receives those that are.
/// @param room   For how many there is room.
/// @return How many were written.
[[nodiscard]] size_t wsmod_choose_trees(const WSModTreeView* view, const WSModTree* trees, size_t count,
                                        WSModTreeDrawn* drawn, size_t room);

#endif
