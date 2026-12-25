// shadow_lighting.hlsl - the shadowed lighting's constants, with the game's own shadow lookup left out
//
// The game's lighting fades its shadow out with the distance from the camera, by cb1[14].w, and leaves the lookup out
// where it is gone. unshadowed_cs copies that cb1 (rows 0-14, bound as b0) with a fade that is over a millimetre from
// the camera: a draw given the copy reads only the shadow the filter put into the G-buffer (shadow_filter.hlsl).
//
// Compiled ahead of time into shadow_lighting_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_sizes.h"

cbuffer Game : register(b0) {
    float4 rows[WSMOD_LIGHT_ROWS];
};

RWByteAddressBuffer unshadowed : register(u0);

#define NO_LOOKUP 1.0e6

[numthreads(WSMOD_LIGHT_ROWS, 1, 1)]
/// One row of the game's cb1 into `unshadowed`: row 14's .w is NO_LOOKUP, the others as they are.
///
/// @param i  The row, 0-14.
void unshadowed_cs(uint i : SV_GroupThreadID) {
    float4 row = rows[i];
    if (i == WSMOD_LIGHT_ROWS - 1) {
        row.w = NO_LOOKUP;
    }
    unshadowed.Store4(i * 16, asuint(row));
}
