// land_patches - which pieces of the far land are drawn, and in what order
//
// The land is drawn as square patches of 16 x 16 steps: near the player small ones with a step of 4 m, further away
// ones twice as large. They lie on a grid that is fixed in the world, so that the land does not swim as the player
// moves. A patch is drawn if it is far enough away, in the picture, and not hidden. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_PATCHES_H
#define WSMOD_DISTANCE_RENDER_LAND_PATCHES_H

#include "land_sizes.h"

#include <stddef.h>
#include <stdint.h>

/// Tells how low and how high the ground of a piece of land lies.
///
/// @param west   Its north-west corner, in the world, in meters.
/// @param north  The same.
/// @param side   Its side.
/// @param low    Receives the lowest, in the world.
/// @param high   Receives the highest.
/// @return False if that is not known.
typedef bool WSModLandRange(float west, float north, float side, float* low, float* high);

/// Tells whether a box is hidden behind something.
///
/// @param scene  The scene it is asked for.
/// @param min    The box's smallest corner, in the world.
/// @param max    Its largest.
/// @return True if nothing of it can show.
typedef bool WSModLandHidden(const uint8_t* scene, const float min[3], const float max[3]);

/// What the patches are chosen by. Distances are in meters.
typedef struct {
    float middle[3]; ///< What distances are measured from, in the world.
    float eye[3]; ///< The camera, relative to it.
    float to_clip[4][4]; ///< From a place relative to it to the screen: each row times that (and 1) is x, y, depth, w.
    float start; ///< Nearer to the middle than this no land is needed.
    WSModLandRange* range;
    WSModLandHidden* hidden;
    const uint8_t* scene; ///< For that.
} WSModPatchView;

/// The patches, as distance_render.hlsl reads them.
typedef struct {
    float inner[4]; ///< The square of small ones: its north-west corner and its south-east one.
    float patches[WSMOD_MOST_PATCHES][4]; ///< Its north-west corner, relative to the middle; its side; 1: a small one.
} WSModPatches;

/// Call to choose the patches. The nearest to the camera come first, so that the graphics card, which draws them in
/// that order, can leave out the pixels of a mountain that stands behind another.
///
/// @param view  What by.
/// @param out   Receives them.
/// @return How many there are.
[[nodiscard]] size_t wsmod_choose_patches(const WSModPatchView* view, WSModPatches* out);

#endif
