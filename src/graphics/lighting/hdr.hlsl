// hdr.hlsl - the finished frame, from the picture the game drew into the swap chain (see hdr_output.h)
//
// Up to white the light is what the system would make of the game's picture without HDR. Past white it goes on, and
// comes to the brightest the monitor has without ever being cut off there.
//
// Compiled ahead of time into hdr_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hdr_sizes.h"

Texture2D<float4> picture : register(t0);

// laid out as Constants in hdr_output.c
cbuffer display : register(b0) {
    float white_nits; // how bright white is; 0: no HDR, the picture is shown as it is
    float room; // how far past white the monitor goes: its brightest in whites, less 1
    float strength; // how far light past white goes: 1 as the picture has it
    uint curve; // WSMOD_HDR_CURVE_...
};

// the colors of BT.709, as the game's are, in BT.2020's, by rows
static const float3x3 TO_2020 = {
    0.627404, 0.329283, 0.043313,
    0.069097, 0.919540, 0.011362,
    0.016391, 0.088013, 0.895595,
};

// PQ (SMPTE ST 2084): from light, 1 being 10000 nits, to the steps of the signal
static const float PQ_MOST = 10000.0;
static const float PQ_M1 = 0.1593017578125;
static const float PQ_M2 = 78.84375;
static const float PQ_C1 = 0.8359375;
static const float PQ_C2 = 18.8515625;
static const float PQ_C3 = 18.6875;

// the steps of a 10-bit buffer
static const float STEPS = 1023.0;

// the light of a picture's steps, 1 being white
//
// @param steps  The color, not below 0; past 1 the curve goes on.
// @return Its light.
float3 light_of(float3 steps) {
    const float3 srgb = steps <= 0.04045 ? steps / 12.92 : pow((steps + 0.055) / 1.055, 2.4);
    return curve == WSMOD_HDR_CURVE_SRGB ? srgb : pow(steps, 2.2);
}

// light past white held below the brightest the monitor has, its hue kept
//
// Nearly the first half of the way there it is left alone, so that bright things keep their shading.
//
// @param light  The light, 1 being white.
// @return The same up to white.
float3 held(float3 light) {
    const float brightest = max(light.r, max(light.g, light.b));
    [branch] if (brightest <= 1) {
        return light;
    }
    [branch] if (room <= 0) {
        return light / brightest;
    }
    const float past = (brightest - 1) * strength;
    const float left_alone = room * WSMOD_HDR_LEFT_ALONE;
    const float rest = room - left_alone;
    const float shown = past <= left_alone ? past : left_alone + rest * (1 - exp((left_alone - past) / rest));
    return light * ((1 + shown) / brightest);
}

// less than a step up or down, another for each pixel: a slow change of color shows no edges between steps
//
// @param at  The pixel.
// @return -0.5 to 0.5 of a step.
float grain(float2 at) {
    return (frac(52.9829189 * frac(dot(at, float2(0.06711056, 0.00583715)))) - 0.5) / STEPS;
}

// The frame's pixel.
//
// @param position  The pixel.
// @return It, as the swap chain's color space has it.
float4 show_ps(float4 position : SV_Position) : SV_Target {
    const float3 drawn = max(picture.Load(int3(position.xy, 0)).rgb, 0);
    [branch] if (white_nits <= 0) {
        return float4(min(drawn, 1) + grain(position.xy), 1);
    }
    const float3 light = mul(TO_2020, held(light_of(drawn))) * (white_nits / PQ_MOST);
    const float3 power = pow(light, PQ_M1);
    const float3 signal = pow((PQ_C1 + PQ_C2 * power) / (1 + PQ_C3 * power), PQ_M2);
    return float4(signal + grain(position.xy), 1);
}
