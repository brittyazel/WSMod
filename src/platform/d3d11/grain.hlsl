// grain.hlsl - less than a step of noise, for a picture that is about to be written in few steps
//
// A slow change of color, as in a sky, shows an edge wherever it goes from one step to the next. With a little added, of
// another amount in each pixel, a pixel between two steps falls on the one or the other as near as it is to them, and from
// afar the change is smooth. The pattern (interleaved gradient noise) stands still and is as even as it can be.
//
// Included by the shaders that write a finished picture.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_GRAIN_HLSL
#define WSMOD_D3D11_GRAIN_HLSL

// What to add to a pixel.
//
// @param at  The pixel.
// @return -0.5 to 0.5 of a step: divide it by how many there are.
float grain(float2 at) {
    return frac(52.9829189 * frac(dot(at, float2(0.06711056, 0.00583715)))) - 0.5;
}

#endif
