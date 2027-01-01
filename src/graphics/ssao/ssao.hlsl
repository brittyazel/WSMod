// ssao.hlsl - the shaders of the ssao feature that put the finished occlusion into the picture (each pass drawn with
// d3d11/fullscreen's triangle); assao.hlsl works it out
//
// Compiled ahead of time into ssao_shaders.h by tools/build_shaders.py (Microsoft fxc under Wine); the loader carries
// the bytecode, so nothing is compiled while the game runs.
//
// The sky's light gets all of the occlusion, through the G-buffer's alpha; the sun's and the lamps' get `direct` of it,
// at the round's end, from the direct passes (see direct_part).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

cbuffer Settings : register(b0) {
    float direct; // 0..1: how much of the occlusion the sun's and the lamps' light gets too
    float3 unused;
};

// the fourth row of the lighting's own constants
cbuffer Surfaces : register(b1) {
    float surface_scale; // what the game multiplies a surface's color and its alpha by
    float3 not_used;
};

Texture2D<float4> surface_texture : register(t0); // direct_ps: the G-buffer's colors; the alpha: how much is glow
Texture2D<float4> before_texture : register(t1); // direct_ps: the lit image as it was before the round
Texture2D<float> ao_texture : register(t2); // the finished occlusion, 1 = open

// The occlusion `ao` reaches the lit image in two parts: the sky's light gets all of it, the rest of the light
// (sun, lamps) `direct` of it. The rest is darkened when the round ends, by multiplying all the light the round added
// by m = lerp(1, ao, direct), which takes the sky's light down by m too; so the G-buffer's alpha gets ao / m, and the
// sky's light comes out ao in the end. (m >= ao, so ao / m is at most 1.)
//
// @param ao  The occlusion, 1 = open.
// @return m.
float direct_part(float ao) {
    return lerp(1, ao, direct);
}

// what the G-buffer's alpha gets: ao / m. Where m is 0 (direct 1 and full occlusion) the direct passes take all the
// light anyway; the floor keeps 0 / 0 from writing NaN into the alpha.
//
// @param ao  The occlusion, 1 = open.
// @return ao / m.
float sky_part(float ao) {
    return ao / max(direct_part(ao), 0.001);
}

// the light the round added, times m: with the blend (color = source + lit image * source alpha) the lit image
// becomes before + (lit - before) * m, so what was in it before the round (the sky, far land, the round's first
// half) stays as it was
//
// What glows by itself is as bright in a corner as in the open. The game adds that with the sky's light, as the surface's
// color times its alpha, so as much of it as the blend takes is given back.
//
// @param pixel  The screen pixel.
// @param ao     The occlusion there, 1 = open.
// @return (before + glow) * (1 - m) in rgb (before: t1, the lit image before the round), m in alpha.
float4 darken(int2 pixel, float ao) {
    const float direct = direct_part(ao);
    const float4 surface = surface_texture.Load(int3(pixel, 0)) * surface_scale;
    const float3 glow = surface.rgb * surface.a;
    return float4((before_texture.Load(int3(pixel, 0)).rgb + glow) * (1 - direct), direct);
}

// the finished occlusion out to the game: the blend state decides where it goes (the alpha, the sky's share, multiplied
// into the G-buffer's ambient occlusion; or the color, the occlusion itself, shown)
//
// @param position  SV_Position: the pixel's center (+0.5).
// @return The occlusion in rgb, the sky's share in alpha.
float4 apply_ps(float4 position : SV_Position) : SV_Target {
    const float ao = ao_texture.Load(int3(position.xy, 0));
    return float4(ao, ao, ao, sky_part(ao));
}

// the direct pass: the round's light darkened by the occlusion's m
//
// @param position  SV_Position: the pixel's center (+0.5).
// @return What darken gives.
float4 direct_ps(float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    return darken(pixel, ao_texture.Load(int3(pixel, 0)));
}
