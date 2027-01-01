// clouds.hlsl - how much of the sun's light the clouds let through to a place, as LightSunSkyPS (build 16042) has it
//
// For the shaders of who lights something the game does not. From the place it goes along one way, the same in every
// zone, up to where the clouds are taken to be, and asks the sky's cube picture there, whose last channel is how much
// cloud there is. With numbers of one's own there would be a line in the shadows where the game's end: they are the
// game's (clouds.h, or the constants of its lighting).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_CLOUDS_HLSL
#define WSMOD_GAME_CLOUDS_HLSL

// sky      The cube picture.
// smooth   A smooth sampler.
// from     The place, from where the clouds' shadows are measured.
// way      The way to the clouds.
// plane    Times (from, 1): how far along that way they are.
// to_sky   Turns a way in the place's space to one in the picture's.
// most     How dark their shadows are at most.
//
// Returns 0 to 1.
float through_clouds(TextureCube<float4> sky, SamplerState smooth, float3 from, float3 way, float4 plane,
                     float3x3 to_sky, float most) {
    const float3 there = from + way * dot(plane, float4(from, 1));
    return 1 - sky.SampleLevel(smooth, mul(to_sky, there), 0).a * most;
}

#endif
