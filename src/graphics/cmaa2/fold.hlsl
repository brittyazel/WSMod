// fold.hlsl - folding the picture, and back (see fold.h); included by cmaa2.hlsl and last_frame.hlsl
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMAA2_FOLD_HLSL
#define WSMOD_CMAA2_FOLD_HLSL

// WSModFold, in a slot none of the game's shaders use, nor lighting's
cbuffer fold : register(b11) {
    float fold_slope;
    float fold_from;
    float fold_to;
    float grain_step; // a step of what the result is drawn into; 0: no grain
};

// The room past what is folded in proportion, and the bend that leaves no kink there.
//
// @return x: what fold_from becomes, y: the room for what is brighter, z: the bend, w: what fold_to is of that room.
float4 fold_past() {
    const float at = fold_slope * fold_from;
    const float rest = max(1 - at, 0.00001); // none for a picture that ends at white
    const float bend = rest / fold_slope;
    return float4(at, rest, bend, (fold_to - fold_from) / (fold_to - fold_from + bend));
}

// A color of the picture, folded.
//
// @param color  The color, not below 0.
// @return It, 0 to 1.
float3 folded(float3 color) {
    const float4 past = fold_past();
    const float3 over = max(color - fold_from, 0);
    return color <= fold_from ? color * fold_slope : past.x + past.y * min(over / (over + past.z), past.w);
}

// The way back.
//
// @param value  What folded gave, or a mix of such.
// @return The color.
float3 unfolded(float3 value) {
    const float4 past = fold_past();
    const float3 share = clamp((value - past.x) / past.y, 0, past.w);
    return value <= past.x ? value / fold_slope : fold_from + past.z * share / (1 - share);
}

// A color as the copy holds it: in 256 steps. Rounded here, as Direct3D leaves a card some freedom in how it does.
//
// @param color  The color.
// @return It.
float3 in_steps(float3 color) {
    return round(saturate(color) * 255) / 255;
}

// What the copy does not hold of a color: what lies between its steps. The game's picture is 16-bit float with
// `lighting`; added to the result, this leaves every pixel without an edge as the game drew it. Folded, a step is a leap
// once it is unfolded, so it goes into what is mixed, not onto it. It is nothing for an 8-bit picture.
//
// @param color  The color, as the game drew it.
// @return It, folded.
float3 between_steps(float3 color) {
    const float3 whole = folded(max(color, 0));
    return whole - in_steps(whole);
}

#endif
