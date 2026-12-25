// shadow_sizes - what the shadow maps, their filter and the code that draws them have in common
//
// Read by the C code and by the shaders alike, so that neither has a copy of its own: only #defines and comments. After
// a change run tools/build_shaders.py; a test compares the compiled shaders with what they were made from.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOWS_SHADOW_SIZES_H
#define WSMOD_SHADOWS_SHADOW_SIZES_H

/// The scenery map shows what is up to this far above the player, in metres (above a height that stays while they jump,
/// so from 17 to 33): trees are far taller, and are cut through there.
#define WSMOD_SCENERY_ABOVE_M 25.0f
/// The cut goes up and down as the player climbs. So that it casts no hard line and the trees' shadows do not come and go
/// on a slope, a shadow from the scenery fades out with the height of what casts it over the ground: from the first of
/// these on, over the second, so that it is gone 3 m below the cut.
#define WSMOD_SCENERY_FADE_M 8.0f
#define WSMOD_SCENERY_HEIGHT_M (WSMOD_SCENERY_ABOVE_M - 3.0f - WSMOD_SCENERY_FADE_M)
/// Texels of a map, each way, to a texel of its overview.
#define WSMOD_OVERVIEW_TILE 32
/// Pixels, each way, to a texel of blocks_ps's result.
#define WSMOD_SHADOW_BLOCK 4
/// The rows of the lighting's constants (cb1) that have to do with the light and its shadow.
#define WSMOD_LIGHT_ROWS 15

#endif
