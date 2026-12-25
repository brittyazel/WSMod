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

#include <stddef.h>

/// The most patches there are, and how many steps one has in each direction.
#define WSMOD_MOST_PATCHES 2048
#define WSMOD_PATCH_STEPS 16

/// How far from the player the game draws land at all, in metres.
constexpr float WSMOD_LAND_END_M = 2048.0f;

/// What they are chosen by. Distances are in metres.
typedef struct {
    float middle[3]; ///< What distances are measured from, in the world.
    float eye[3]; ///< The camera, relative to it.
    float forward[3]; ///< Where it looks.
    float start; ///< Nearer to the middle than this no land is needed.
} WSModPatchView;

/// The patches, as distance_render.hlsl reads them.
typedef struct {
    float inner[4]; ///< The square of small ones: its north-west corner and its south-east one.
    float patches[WSMOD_MOST_PATCHES][4]; ///< Its north-west corner, relative to the middle; its side; 1: a small one.
} WSModPatches;

/// Call to choose the patches.
///
/// @param view  What by.
/// @param out   Receives them.
/// @return How many there are.
[[nodiscard]] size_t wsmod_choose_patches(const WSModPatchView* view, WSModPatches* out);

#endif
