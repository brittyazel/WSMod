// hdr.hlsl - the finished frame, from the picture the game drew into the swap chain (see hdr_output.h)
//
// Up to white the light is what an ordinary monitor makes of the game's picture. Past white it goes on, and
// comes to the brightest the monitor has without ever being cut off there.
//
// Compiled ahead of time into hdr_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../platform/d3d11/grain.hlsl"
#include "../../platform/game/picture_light.h"
#include "hdr_sizes.h"

Texture2D<float4> picture : register(t0);

// laid out as WSModHdrLook (hdr_look.h)
cbuffer display : register(b0) {
    uint way; // WSMOD_SHOWN_...
    float white_nits; // how bright white is, in HDR
    float room; // how far past white the monitor goes: its brightest in whites, less 1
    float unused;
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

// the steps of the buffer, which has 10 bits a color. Without HDR what comes after it may have 8: a monitor, or a copy
static const float STEPS = 1023.0;
static const float STEPS_WITHOUT = 255.0;

// the light of a picture's steps, 1 being white
//
// @param steps  The color, not below 0; past 1 the curve goes on.
// @return Its light.
float3 light_of(float3 steps) {
    return pow(steps, WSMOD_PICTURE_POWER);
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
    const float past = brightest - 1;
    const float left_alone = room * WSMOD_PICTURE_LEFT_ALONE;
    const float rest = room - left_alone;
    const float shown = past <= left_alone ? past : left_alone + rest * (1 - exp((left_alone - past) / rest));
    return light * ((1 + shown) / brightest);
}

// light as HDR10 has it: in BT.2020's colors and PQ's steps
//
// @param nits   The light, in BT.709's colors.
// @param pixel  Where, for the grain that hides the steps.
// @return The signal.
float3 in_hdr10(float3 nits, float2 pixel) {
    const float3 power = pow(mul(TO_2020, nits) / PQ_MOST, PQ_M1);
    return pow((PQ_C1 + PQ_C2 * power) / (1 + PQ_C3 * power), PQ_M2) + grain(pixel) / STEPS;
}

// The frame's pixel. Both ways of HDR show the same light; they only write it down differently.
//
// @param position  The pixel.
// @return It, as the swap chain's color space has it.
float4 show_ps(float4 position : SV_Position) : SV_Target {
    const float3 drawn = max(picture.Load(int3(position.xy, 0)).rgb, 0);
    [branch] if (way == WSMOD_SHOWN_SDR) {
        return float4(min(drawn, 1) + grain(position.xy) / STEPS_WITHOUT, 1);
    }
    const float3 nits = held(light_of(drawn)) * white_nits;
    [branch] if (way == WSMOD_SHOWN_SCRGB) {
        return float4(nits / WSMOD_HDR_SCRGB_NITS, 1); // float has no steps to hide
    }
    return float4(in_hdr10(nits, position.xy), 1);
}
