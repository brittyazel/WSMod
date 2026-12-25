// cmaa2.hlsl - Intel's CMAA2 (libs/cmaa2) in place of the game's FXAA
//
// CMAA2's four compute shaders come from its own file, which is only told here what it works on: a texture of ours,
// 8 bits a channel, read as light (an sRGB view) and written as stored (its own conversion). The two pixel shaders put
// the game's picture into that texture and, in the game's own draw in place of its FXAA shader, the result back.
//
// Compiled ahead of time into cmaa2_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#define CMAA2_STATIC_QUALITY_PRESET 3 // the finest of its four
#define CMAA2_EDGE_DETECTION_LUMA_PATH 0 // edges by colour, its better way
#define CMAA2_UAV_STORE_TYPED 1
#define CMAA2_UAV_STORE_TYPED_UNORM_FLOAT 1
#define CMAA2_UAV_STORE_CONVERT_TO_SRGB 1

#include "../../../libs/cmaa2/CMAA2.hlsl"

Texture2D g_result : register(t10); // out of the way of what the game binds for its FXAA

// The game's picture, bound at t0, as it is.
//
// @param position  The pixel.
// @return Its colour and alpha.
float4 take_ps(float4 position : SV_Position) : SV_Target {
    return g_inoutColorReadonly.Load(int3(position.xy, 0));
}

// The result, with the picture's alpha: CMAA2 does not keep it.
//
// @param position  The pixel.
// @return Its colour and alpha.
float4 give_ps(float4 position : SV_Position) : SV_Target {
    const int3 at = int3(position.xy, 0);
    return float4(g_result.Load(at).rgb, g_inoutColorReadonly.Load(at).a);
}
