// land_patches - which pieces of the far land are drawn
//
// The land is drawn as square patches of 16 x 16 steps: near the player small ones with a step of 4 m, further away
// ones twice as large. They lie on a grid that is fixed in the world, so that the land does not swim as the player
// moves. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_PATCHES_H
#define WSMOD_DISTANCE_RENDER_LAND_PATCHES_H

#include "land_sizes.h"

#include <stddef.h>


/// What they are chosen by. Distances are in metres.
typedef struct {
    float middle[3]; ///< What distances are measured from, in the world.
    float eye[3]; ///< The camera, relative to it.
    float forward[3]; ///< Where it looks.
    float start; ///< Nearer to the middle than this no land is needed.
    /// Asked of each patch in reach that may be ahead: true if nothing of it can be seen. nullptr: none is hidden.
    ///
    /// @param context  The `context` field below.
    /// @param west     The patch's north-west corner, relative to the middle.
    /// @param north    The same.
    /// @param side     Its side.
    bool (*hidden)(const void* context, float west, float north, float side);

    const void* context; ///< Passed to `hidden`.
} WSModPatchView;

/// The patches, as distance_render.hlsl reads them.
typedef struct {
    float inner[4]; ///< The square of small ones: its north-west corner and its south-east one.
    float patches[WSMOD_MOST_PATCHES][4]; ///< Its north-west corner, relative to the middle; its side; 1: a small one.
} WSModPatches;

/// Call to learn how a depth is turned into metres along the view: metres = out[1] / (depth - out[0]).
///
/// It is taken from the projection alone. Worked out of the matrix from the world to the screen, whose numbers are
/// rounded differently for each way the camera looks, it was up to 3.5 m off at 600 m: enough for a cliff to be taken
/// for ground from one angle and not from the next.
///
/// @param projection  The camera's: the numbers for each of a place's x, y, z and 1, one after the other.
/// @param out         Receives the two.
void wsmod_land_depth_scale(const float projection[4][4], float out[2]);

/// Call to learn whether a box lies outside what the camera sees.
///
/// @param to_clip  From a place to the screen: each row times the place (and 1) is x, y, depth and w there.
/// @param min      The box's smallest corner.
/// @param max      Its largest.
/// @return True if all of it is behind the camera or past one side of the picture; a box that is only near the picture
///         can count as in view.
[[nodiscard]] bool wsmod_box_out_of_view(const float to_clip[4][4], const float min[3], const float max[3]);

/// Call to choose the patches. The nearest to the camera come first, so that the graphics card, which draws them in
/// that order, can leave out the pixels of a mountain that stands behind another.
///
/// @param view  What by.
/// @param out   Receives them.
/// @return How many there are.
[[nodiscard]] size_t wsmod_choose_patches(const WSModPatchView* view, WSModPatches* out);

#endif
