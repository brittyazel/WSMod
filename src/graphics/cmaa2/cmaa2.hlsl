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
#define CMAA2_EDGE_DETECTION_LUMA_PATH 0 // edges by color, its better way
#define CMAA2_UAV_STORE_TYPED 1
#define CMAA2_UAV_STORE_TYPED_UNORM_FLOAT 1
#define CMAA2_UAV_STORE_CONVERT_TO_SRGB 1

#include "../../../libs/cmaa2/CMAA2.hlsl"
#include "fold.hlsl"

Texture2D g_result : register(t10); // out of the way of what the game binds for its FXAA

// The game's picture, bound at t0, as the copy holds it.
//
// @param at    The pixel.
// @param wide  The picture goes past white.
// @return Its color and alpha.
float4 take(int3 at, bool wide) {
    const float4 drawn = g_inoutColorReadonly.Load(at);
    return float4(in_steps(wide ? folded(max(drawn.rgb, 0)) : drawn.rgb), drawn.a);
}

// For a picture up to white.
//
// @param position  The pixel.
// @return Its color and alpha.
float4 take_ps(float4 position : SV_Position) : SV_Target {
    return take(int3(position.xy, 0), false);
}

// For one that goes past it.
//
// @param position  The pixel.
// @return Its color and alpha.
float4 take_wide_ps(float4 position : SV_Position) : SV_Target {
    return take(int3(position.xy, 0), true);
}

// A pixel of the result as the game's picture would have it, with that one's alpha, which CMAA2 does not keep.
//
// The game's picture is 16-bit float with `lighting`: what lies between the copy's 256 steps is added again, so that
// every pixel without an edge is exactly as the game drew it. It is nothing for an 8-bit picture.
//
// @param color  The result.
// @param at     The pixel.
// @param wide   The picture goes past white.
// @return Its color and alpha.
float4 given(float3 color, int3 at, bool wide) {
    const float4 drawn = g_inoutColorReadonly.Load(at);
    const float3 held = max(wide ? folded(max(drawn.rgb, 0)) : min(drawn.rgb, 1), 0);
    const float3 whole = color + held - in_steps(held);
    return float4(wide ? unfolded(whole) : whole, drawn.a);
}

// The result.
//
// @param position  The pixel.
// @return Its color and alpha.
float4 give_ps(float4 position : SV_Position) : SV_Target {
    const int3 at = int3(position.xy, 0);
    return given(g_result.Load(at).rgb, at, false);
}

// What became of the result of a picture that goes past white once the last frame was mixed in: that has what lies
// between the steps already (last_frame.hlsl).
//
// @param position  The pixel.
// @return Its color and alpha.
float4 give_wide_ps(float4 position : SV_Position) : SV_Target {
    const int3 at = int3(position.xy, 0);
    return float4(unfolded(g_result.Load(at).rgb), g_inoutColorReadonly.Load(at).a);
}

static const float3 BRIGHT = float3(0.299, 0.587, 0.114);
static const float SOFTENED = 0.75; // so much of the pixels around at most, as FXAA has it at its highest level

// A pixel of the result; what stands out from the pixels beside it is mixed with those around, by FXAA's rule: small
// things flicker less as the camera moves.
//
// @param at  The pixel.
// @return Its color.
float3 softened(int3 at) {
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
        return now;
    }
    const float stands_out = abs(dot(beside, 0.25) - own) / range;
    const float share = saturate((stands_out - 0.25) / 0.75) * SOFTENED;
    const float3 all = now + up + down + left + right + g_result.Load(at, int2(-1, -1)).rgb +
        g_result.Load(at, int2(1, -1)).rgb + g_result.Load(at, int2(-1, 1)).rgb + g_result.Load(at, int2(1, 1)).rgb;
    return lerp(now, all / 9, share);
}

// The result with that.
//
// @param position  The pixel.
// @return Its color and alpha.
float4 give_soft_ps(float4 position : SV_Position) : SV_Target {
    const int3 at = int3(position.xy, 0);
    return given(softened(at), at, false);
}

// The same for a picture that goes past white.
//
// @param position  The pixel.
// @return Its color and alpha.
float4 give_soft_wide_ps(float4 position : SV_Position) : SV_Target {
    const int3 at = int3(position.xy, 0);
    return given(softened(at), at, true);
}
