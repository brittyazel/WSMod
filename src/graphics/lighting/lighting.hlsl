// lighting.hlsl - the lighting feature's shaders: the game's last colour pass (WorldPS) and the first step of its bloom
// (Downsample1_2PS#1) again, and counting the light
//
// The light target is 16-bit float here, so what it holds can be brighter than 1. WorldPS works out the final picture
// from it: these do what the game's two variants do, with the brightest colours rolled off below 1 rather than cut off
// there. The result is still cut off at 1 as an 8-bit target did, since the picture goes into one of the light targets
// too and later passes blend onto it. The _show ones paint the pixels whose light 8 bits would have cut off.
//
// Compiled ahead of time into lighting_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../platform/d3d11/thread_groups.h"
#include "../../platform/game/shading.h"

// the light, the bloom and (one variant) the colour-grading table, in the game's slots
Texture2D<float4> light_texture : register(t0);
Texture2D<float4> bloom_texture : register(t1);
Texture3D<float4> grading_texture : register(t2);
SamplerState light_sampler : register(s0);
SamplerState bloom_sampler : register(s1);
SamplerState grading_sampler : register(s2);

// WorldPS's constants
cbuffer world : register(b0) {
    float gamma_power; // the last step: the colour to this power
    float saturation;
    float contrast; // about contrast_middle
    float gain;
    float4 grey_tint; // rgb: what grey is, times the luminance
    float3 contrast_middle;
    float light_power; // the first step: the light to this power
};

// the feature's settings, laid out as WSModLightingConstants, in a slot none of the game's shaders use
cbuffer settings : register(b12) {
    float highlight_start; // colours whose brightest channel is above this are rolled off
    float light_limit; // the light is cut off at this before the bloom is added
    float bloom_limit; // the brightest light the bloom is given, 1 to 4
    float sky_brightness; // what a sky as bright as white is multiplied by at this hour: 1 at night
    float keep_hue; // how much of its hue a colour above highlight_start keeps, 0 to 1
    float3 not_used;
};

// the roll-off reaches 1 at this brightness
static const float ROLL_OFF_END = 8.0;
// a colour keeps its hue up to this brightness, and is white at ROLL_OFF_END
static const float WHITENING_START = 2.0;
// the brightest light the bloom's 8-bit pictures can hold: their alpha is (brightness - 1) / 3
static const float BLOOM_MOST = 4.0;

// a bit of sky as bright as this to the eye gets none of sky_brightness, and from the second on all of it
static const float PALE_FROM = 0.2;
static const float PALE_FULL = 0.7;

// above this, 8 bits would have rounded down to white (half a step of 1/255 above it)
static const float WHITE = 1.0 + 0.5 / 255.0;
// below this, light counts as negative (half a step under black)
static const float BLACK = -0.5 / 255.0;

// clip_cs's counts: eight 32-bit values, laid out as WSModClipCounts
RWByteAddressBuffer counts : register(u0);
static const uint COUNTERS = 7;
groupshared uint group_counts[COUNTERS];
groupshared uint group_peak; // a float's bits: positive floats sort as their bits do

// what the vertex shader (DefaultVS) hands on, in the order the game's has it
struct Input {
    float4 position : SV_Position;
    float4 color : COLOR;
    float2 uv : TEXCOORD;
};

// whether a channel is infinite or not a number: every exponent bit set
//
// @param rgb  The colour.
// @return True if one is.
bool is_invalid(float3 rgb) {
    return any((asuint(rgb) & 0x7f800000) == 0x7f800000);
}

// a colour's brightest channel
//
// @param rgb  The colour.
// @return It.
float brightest(float3 rgb) {
    return max(rgb.r, max(rgb.g, rgb.b));
}

// WorldPS up to its colour-grading table
//
// Light below 0 is taken as 0, as an 8-bit target stored it. The game's power is of the light without its sign, which
// made dark pixels bright once float kept a sum that light draws had taken below 0.
//
// @param light  The light, from the light target.
// @param uv     Where on the screen.
// @return The colour, not cut off.
float3 grade(float3 light, float2 uv) {
    float3 color = pow(clamp(light, 0, light_limit), light_power) + bloom_texture.Sample(bloom_sampler, uv).rgb;
    const float luminance = dot(color, float3(WSMOD_EYE_RED, WSMOD_EYE_GREEN, WSMOD_EYE_BLUE));
    const float3 grey = luminance * grey_tint.rgb;
    color = (color - grey) * saturation + grey;
    color = (color - contrast_middle) * contrast + contrast_middle;
    return color * gain;
}

// a brightness rolled off: up to highlight_start it is left as it is, above it follows a curve that starts with the
// slope of 1 and reaches 1 at ROLL_OFF_END
//
// @param brightness  It.
// @return It, at most 1 if highlight_start is below 1.
float3 level_off(float3 brightness) {
    const float range = max(1 - highlight_start, 1e-4);
    const float end = (ROLL_OFF_END - highlight_start) / range;
    const float3 above = clamp((brightness - highlight_start) / range, 0, end);
    const float3 rolled = highlight_start + range * above * (1 + above / (end * end)) / (1 + above);
    return brightness <= highlight_start ? brightness : rolled;
}

// a colour with its brightest part rolled off, so that what would be cut off at 1 keeps its shading
//
// Each channel levels off by itself: on ground lit past white the red is at its end, and the green and blue still tell
// one stone from the next, as in the game. All three scaled as one keep the hue, but with it everything that bright is
// one colour: red ground in an evening's sun was a flat orange. keep_hue is how much of that is mixed in. The very
// brightest colours go to white.
//
// @param color  The graded colour, not cut off.
// @return The colour, its brightest channel at most 1 if highlight_start is below 1.
float3 roll_off(float3 color) {
    const float brightness = brightest(color);
    if (brightness <= highlight_start) {
        return color;
    }
    const float rolled = level_off(brightness).x;
    const float whitening = smoothstep(WHITENING_START, ROLL_OFF_END, brightness);
    const float3 as_one = lerp(color * (rolled / brightness), rolled, whitening);
    return lerp(level_off(color), as_one, keep_hue);
}

// a colour through the grading table, which is 16 texels a side: 0 and 1 are the middles of its end texels
//
// @param color  The colour.
// @return What the table has for it.
float3 look_up(float3 color) {
    return grading_texture.Sample(grading_sampler, color * 0.9375 + 0.03125).rgb;
}

// the last step of WorldPS, cut off at 1 as an 8-bit target does
//
// @param color  The graded colour.
// @param alpha  The light target's alpha, which WorldPS hands on.
// @return The pixel.
float4 finish(float3 color, float alpha) {
    return saturate(float4(pow(abs(color), gamma_power), alpha));
}

// the picture with a pixel painted by how much of its light 8 bits would have cut off
//
// @param picture  The finished pixel.
// @param light    Its light.
// @return The pixel, painted if it is brighter than white or not a number.
float4 paint(float4 picture, float3 light) {
    const float brightness = brightest(light);
    float3 mark = float3(1, 1, 0);
    if (is_invalid(light)) {
        mark = float3(0, 1, 1);
    } else if (brightness <= WHITE) {
        return picture;
    } else if (brightness > 4) {
        mark = float3(1, 0, 1);
    } else if (brightness > 2) {
        mark = float3(1, 0, 0);
    } else if (brightness > 1.25) {
        mark = float3(1, 0.5, 0);
    }
    return float4(lerp(picture.rgb, mark, 0.75), picture.a);
}

// Downsample1_2PS#1, the bloom's first step: the light at half size, its colour up to 1 and what it is times that in
// the alpha. The game's keeps light up to 4; this up to bloom_limit (at 1 it gives what an 8-bit light target gave).
//
// @param input  From the vertex shader.
// @return The pixel.
float4 bloom_ps(Input input) : SV_Target {
    const float3 light = light_texture.Sample(light_sampler, input.uv).rgb;
    const float scale = min(max(brightest(light), 1), bloom_limit);
    return saturate(float4(light / scale, (scale - 1) / (BLOOM_MOST - 1)));
}

// SkyPS: the sky behind its clouds (#0), and the picture of it the haze takes its colour from (#1)
//
// The game's sky is as bright as white by day, so nothing on it can be brighter: its clouds hardly show. The brighter
// it is to the eye, the more of sky_brightness it gets. Whether it is day is not told by that: it is in sky_brightness.
//
// @param position  Not used.
// @param color     The sky's colour, and for #1 its alpha.
// @return The pixel.
float4 sky_haze_ps(float4 position : SV_Position, float4 color : COLOR) : SV_Target {
    const float3 sky = min(color.rgb, 1.5);
    const float pale = smoothstep(PALE_FROM, PALE_FULL, dot(sky, float3(WSMOD_EYE_RED, WSMOD_EYE_GREEN, WSMOD_EYE_BLUE)));
    return float4(sky * lerp(1, sky_brightness, pale), color.a);
}

// SkyPS#0, whose alpha is 0
//
// @param position  Not used.
// @param color     The sky's colour.
// @return The pixel.
float4 sky_ps(float4 position : SV_Position, float4 color : COLOR) : SV_Target {
    return float4(sky_haze_ps(position, color).rgb, 0);
}

// WorldPS#0, without a grading table
//
// @param input  From the vertex shader.
// @return The pixel.
float4 world_ps(Input input) : SV_Target {
    const float4 light = light_texture.Sample(light_sampler, input.uv);
    return finish(roll_off(grade(light.rgb, input.uv)), light.a);
}

// WorldPS#1, with a grading table
//
// @param input  From the vertex shader.
// @return The pixel.
float4 world_graded_ps(Input input) : SV_Target {
    const float4 light = light_texture.Sample(light_sampler, input.uv);
    return finish(look_up(roll_off(grade(light.rgb, input.uv))), light.a);
}

// world_ps, painted
//
// @param input  From the vertex shader.
// @return The pixel.
float4 world_show_ps(Input input) : SV_Target {
    const float4 light = light_texture.Sample(light_sampler, input.uv);
    return paint(finish(roll_off(grade(light.rgb, input.uv)), light.a), light.rgb);
}

// world_graded_ps, painted
//
// @param input  From the vertex shader.
// @return The pixel.
float4 world_graded_show_ps(Input input) : SV_Target {
    const float4 light = light_texture.Sample(light_sampler, input.uv);
    return paint(finish(look_up(roll_off(grade(light.rgb, input.uv))), light.a), light.rgb);
}

// counts the light target's pixels by brightness, 16 by 16 at a time: each group adds up its own, then adds that to
// the buffer (zeroed before the dispatch)
//
// @param pixel  The pixel.
// @param index  The pixel's number in its group.
[numthreads(WSMOD_CLIP_GROUP_PIXELS, WSMOD_CLIP_GROUP_PIXELS, 1)]
void clip_cs(uint3 pixel : SV_DispatchThreadID, uint index : SV_GroupIndex) {
    if (index < COUNTERS) {
        group_counts[index] = 0;
    }
    if (index == 0) {
        group_peak = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    uint2 size;
    light_texture.GetDimensions(size.x, size.y);
    if (all(pixel.xy < size)) {
        const float3 light = light_texture.Load(int3(pixel.xy, 0)).rgb;
        InterlockedAdd(group_counts[0], 1);
        if (is_invalid(light)) {
            InterlockedAdd(group_counts[5], 1);
        } else {
            if (any(light < BLACK)) {
                InterlockedAdd(group_counts[6], 1);
            }
            const float brightness = max(brightest(light), 0);
            InterlockedMax(group_peak, asuint(brightness));
            if (brightness > WHITE) {
                InterlockedAdd(group_counts[1], 1);
            }
            if (brightness > 1.25) {
                InterlockedAdd(group_counts[2], 1);
            }
            if (brightness > 2) {
                InterlockedAdd(group_counts[3], 1);
            }
            if (brightness > 4) {
                InterlockedAdd(group_counts[4], 1);
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();

    if (index < COUNTERS) {
        counts.InterlockedAdd(index * 4, group_counts[index]);
    }
    if (index == 0) {
        counts.InterlockedMax(COUNTERS * 4, group_peak);
    }
}
