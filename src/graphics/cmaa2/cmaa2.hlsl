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

static const float3 BRIGHT = float3(0.299, 0.587, 0.114);
static const float SOFTENED = 0.75; // so much of the pixels around at most, as FXAA has it at its highest level

// The same with what stands out from the pixels beside it mixed with those around, by FXAA's rule: small things flicker
// less as the camera moves.
//
// @param position  The pixel.
// @return Its colour and alpha.
float4 give_soft_ps(float4 position : SV_Position) : SV_Target {
    const int3 at = int3(position.xy, 0);
    const float alpha = g_inoutColorReadonly.Load(at).a;
    const float3 now = g_result.Load(at).rgb;
    const float3 up = g_result.Load(at, int2(0, -1)).rgb;
    const float3 down = g_result.Load(at, int2(0, 1)).rgb;
    const float3 left = g_result.Load(at, int2(-1, 0)).rgb;
    const float3 right = g_result.Load(at, int2(1, 0)).rgb;
    const float4 beside = float4(dot(up, BRIGHT), dot(down, BRIGHT), dot(left, BRIGHT), dot(right, BRIGHT));
    const float own = dot(now, BRIGHT);
    const float most = max(own, max(max(beside.x, beside.y), max(beside.z, beside.w)));
    const float least = min(own, min(min(beside.x, beside.y), min(beside.z, beside.w)));
    const float range = most - least;
    [branch] if (range < max(most / 8, 1.0 / 24)) {
        return float4(now, alpha);
    }
    const float stands_out = abs(dot(beside, 0.25) - own) / range;
    const float share = saturate((stands_out - 0.25) / 0.75) * SOFTENED;
    const float3 all = now + up + down + left + right + g_result.Load(at, int2(-1, -1)).rgb +
        g_result.Load(at, int2(1, -1)).rgb + g_result.Load(at, int2(-1, 1)).rgb + g_result.Load(at, int2(1, 1)).rgb;
    return float4(lerp(now, all / 9, share), alpha);
}
