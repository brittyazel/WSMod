// fold.h - a picture that goes past white, folded into 0 to 1: for cmaa2.hlsl and last_frame.hlsl
//
// Only for the shader compiler, which both include it in.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMAA2_FOLD_H
#define WSMOD_CMAA2_FOLD_H

// In HDR the picture goes past white, which the copy's 8 bits do not. So there CMAA2 works on the picture folded into 0
// to 1, as a monitor of some 450 nits shows it: all in proportion to a little past white, then closer and closer
// together. An edge against the sun is then smoothed as it is seen: a plain mean of the two is nearly as bright as the
// sun.
// what colors up to FOLD_FROM are multiplied by: white among them, so that a mix is right
static const float FOLD_SLOPE = 0.7;
static const float FOLD_FROM = 1.22;
static const float FOLD_AT = FOLD_SLOPE * FOLD_FROM; // what FOLD_FROM becomes
static const float FOLD_REST = 1 - FOLD_AT; // the room for what is brighter
static const float FOLD_BEND = FOLD_REST / FOLD_SLOPE; // so that there is no kink
// The brightest color kept, in the picture's steps: about 1500 nits with white at 203. What is brighter is this bright: the
// steps lie so far apart up there that the sun, 4 to 8 times white, had patches that came and went.
static const float FOLD_TO = 2.5;
static const float FOLD_MOST = (FOLD_TO - FOLD_FROM) / (FOLD_TO - FOLD_FROM + FOLD_BEND); // what it is of that room

// A color of the picture, folded.
//
// @param color  The color, not below 0.
// @return It, 0 to 1.
float3 folded(float3 color) {
    const float3 past = max(color - FOLD_FROM, 0);
    return color <= FOLD_FROM ? color * FOLD_SLOPE : FOLD_AT + FOLD_REST * min(past / (past + FOLD_BEND), FOLD_MOST);
}

// The way back.
//
// @param value  What folded gave, or a mix of such.
// @return The color.
float3 unfolded(float3 value) {
    const float3 share = clamp((value - FOLD_AT) / FOLD_REST, 0, FOLD_MOST);
    return value <= FOLD_AT ? value / FOLD_SLOPE : FOLD_FROM + FOLD_BEND * share / (1 - share);
}

// A color as the copy holds it: in 256 steps. Rounded here, as Direct3D leaves a card some freedom in how it does.
//
// @param color  The color.
// @return It.
float3 in_steps(float3 color) {
    return round(saturate(color) * 255) / 255;
}

#endif
