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

// What CMAA2 compares two colors as: an edge is a difference of 0.05. As light's root alone, which is its own way, that is
// a twentieth of white everywhere, and the edges of a night differ by less: they were left jagged. So dark colors are
// drawn apart, the darkest to five times as far, and those from half of white on hardly.
//
// color  The color, as light.
float3 edge_curve(float3 color) {
    const float3 root = sqrt(color);
    return root + 0.4 * root / (root + 0.1);
}
#define CMAA2_EDGE_DETECTION_CURVE edge_curve

#include "../../../libs/cmaa2/CMAA2.hlsl"
#include "fold.hlsl"
#include "../../platform/d3d11/grain.hlsl"

Texture2D g_result : register(t10); // out of the way of what the game binds for its FXAA

// The game's picture, bound at t0, as the copy holds it.
//
// @param position  The pixel.
// @return Its color and alpha.
float4 take_ps(float4 position : SV_Position) : SV_Target {
    const float4 drawn = g_inoutColorReadonly.Load(int3(position.xy, 0));
    return float4(in_steps(folded(max(drawn.rgb, 0))), drawn.a);
}

static const float3 BRIGHT = float3(0.299, 0.587, 0.114);
static const float SOFTENED = 0.75; // so much of the pixels around at most, as FXAA has it at its highest level
static const float THIN_LINE = 0.04; // a line is brighter than the pixels on both sides of it by this

// A pixel of the result; what stands out from the pixels beside it is mixed with those around, by FXAA's rule: small
// things flicker less as the camera moves.
//
// @param at          The pixel.
// @param lines_only  Only those of a bright line one pixel thin: what is so thin is there in one pixel and gone in the
//                    next, and a metal edge in the light was a row of dashes.
// @return Its color.
float3 softened(int3 at, bool lines_only) {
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
    const float over_sides = max(own - max(beside.x, beside.y), own - max(beside.z, beside.w));
    [branch] if (range < max(most / 8, 1.0 / 24) || (lines_only && over_sides < THIN_LINE)) {
        return now;
    }
    const float stands_out = abs(dot(beside, 0.25) - own) / range;
    const float share = saturate((stands_out - 0.25) / 0.75) * SOFTENED;
    const float3 all = now + up + down + left + right + g_result.Load(at, int2(-1, -1)).rgb +
        g_result.Load(at, int2(1, -1)).rgb + g_result.Load(at, int2(-1, 1)).rgb + g_result.Load(at, int2(1, 1)).rgb;
    return lerp(now, all / 9, share);
}

// What became of the result once the last frame was mixed in, its thin bright lines softened, with the
// picture's alpha, which CMAA2 does not keep.
//
// @param position  The pixel.
// @return Its color and alpha.
float4 give_ps(float4 position : SV_Position) : SV_Target {
    const int3 at = int3(position.xy, 0);
    return float4(unfolded(softened(at, true)) + grain(position.xy) * grain_step,
                  g_inoutColorReadonly.Load(at).a);
}

// The result by itself, with that.
//
// @param position  The pixel.
// @return Its color and alpha.
float4 give_soft_ps(float4 position : SV_Position) : SV_Target {
    const int3 at = int3(position.xy, 0);
    const float4 drawn = g_inoutColorReadonly.Load(at);
    return float4(unfolded(softened(at, false) + between_steps(drawn.rgb)) + grain(position.xy) * grain_step, drawn.a);
}
