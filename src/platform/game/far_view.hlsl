// far_view.hlsl - what is seen behind the view distance, and how it is lit (see far_view.h)
//
// For the shaders of who draws there.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_FAR_VIEW_HLSL
#define WSMOD_GAME_FAR_VIEW_HLSL

#include "map_sizes.h"
#include "shading.h"

cbuffer Far : register(b11) { // laid out as WSModFarConstants (far_view.h)
    float4 sky[9]; // the sky's light in nine numbers
    float4 sun;
    float4 to_sun; // in the light's space
    float4 light_axes[3]; // the axes of that space, in the world
    float4 middle; // what distances are measured from, in the world
    float4 haze; // x: thickness per square meter, y: full
    float4 to_picture; // from a pixel to the sky's picture
    float4 to_clip[4]; // from a place relative to the middle to the screen
    float4 eye; // relative to the middle
    float4 axes[3]; // of the view, in the world: to the right, up, and forward
    float4 view; // xy: 1 / how much it is stretched; zw: from the depth to meters along it
    float4 screen; // xy: 1 / its size; zw: where the detailed world starts to fade, and where it is gone
    float4 own_glow; // how bright what glows by itself is drawn: x times; y, z: from where on and how much the bloom adds
    float4 clouds; // where their shadows are measured from, relative to the middle; w: how dark they are at most
};

TextureCube<float4> sky_around : register(t18); // its alpha is how much cloud there is
Texture2D<float> world_depth : register(t25); // the detailed world's
Texture2D<float4> sky_picture : register(t26); // blurred: the haze takes its color from it
SamplerState wrapped : register(s14); // anisotropic
SamplerState wrapped_smooth : register(s15);

static const float END_FADE_M = 1800; // from here on the land fades into the sky, ...
static const float END_M = WSMOD_LAND_END_M; // ... to be gone where the game's ends

// The way all shadows of clouds fall from, in the world, and how high the clouds are taken to be, in meters. Both are
// the game's own (0xb7a860 and 0xc403c0, build 16042), and the same in every zone: with others there would be a line in the
// shadows where the detailed world ends.
static const float3 TO_CLOUDS = float3(-0.5, 0.70710678, -0.5);
static const float CLOUDS_UP_M = 500;

// How much of the sun's light the clouds let through to a place, as LightSunSkyPS works it out.
//
// place  Where it is, relative to the middle.
float under_clouds(float3 place) {
    const float3 from = place - clouds.xyz;
    const float3 there = from + TO_CLOUDS * ((CLOUDS_UP_M - from.y) / TO_CLOUDS.y);
    // the cube has south and north the other way around
    return 1 - sky_around.SampleLevel(wrapped_smooth, float3(there.xy, -there.z), 0).a * clouds.w;
}

// What is drawn of a thing's own glow. In all it gives own_glow.x times its light; of what is bright enough for the bloom
// that is a part, and so much less is drawn.
float3 glow_drawn(float3 glow) {
    const float in_all = max(glow.r, max(glow.g, glow.b)) * own_glow.x;
    const float itself = in_all <= own_glow.y ? in_all : (in_all + own_glow.y * own_glow.z) / (1 + own_glow.z);
    return glow * own_glow.x * (itself / max(in_all, 0.0001));
}

// The sky's light on a surface, as the game's shaders add the nine numbers up.
float3 sky_light(float3 normal) {
    const float3 even = WSMOD_SKY_EVEN * sky[0].rgb;
    const float3 across = WSMOD_SKY_ACROSS * (sky[2].rgb * normal.z - sky[1].rgb * normal.y - sky[3].rgb * normal.x);
    const float3 pairs = WSMOD_SKY_PAIR *
        (sky[4].rgb * normal.x * normal.y - sky[5].rgb * normal.y * normal.z - sky[7].rgb * normal.z * normal.x);
    const float3 squares = WSMOD_SKY_DEPTH_SQUARED * sky[6].rgb * (normal.z * normal.z - 1.0 / 3.0) +
        WSMOD_SKY_DIFFERENCE * sky[8].rgb * (normal.x * normal.x - normal.y * normal.y);
    return max(even + across + pairs + squares, 0);
}

// What the haze makes of a color, as FogPS (build 16042) lays it: by the way from the camera, which from high up is
// longer than that along the ground.
//
// place  Where it is, relative to the middle.
// most   How much of it the haze hides at most, 0 to 1.
float3 hazy(float3 color, float4 position, float3 place, float most) {
    const float2 in_sky = (position.xy - 0.5) * to_picture.xy + to_picture.zw;
    const float4 behind = sky_picture.SampleLevel(wrapped_smooth, in_sky, 0);
    const float through = length(place - eye.xyz);
    const float thin = saturate((1 - exp2(-(through * through + through) * haze.x * behind.a)) * haze.y);
    return lerp(color, behind.rgb, min(thin, most));
}

// A direction in the light's space.
float3 in_light(float3 way) {
    return float3(dot(light_axes[0].xyz, way), dot(light_axes[1].xyz, way), dot(light_axes[2].xyz, way));
}

// How much of the land there is so far away: it goes over into the sky that is drawn behind it, whatever that looks
// like. From high up the land ends well below the horizon, where any one color would end in a line. Only the last of
// it, which the haze has all but hidden: what is in the sky shows through land that fades, and a peak half gone is a
// ghost.
float land_left(float distance) {
    return 1 - smoothstep(END_FADE_M, END_M, distance);
}

// How far along the view something is, in meters.
//
// depth  Its depth, less than 1.
float meters_along(float depth) {
    return view.w / (depth - view.z);
}

#endif
