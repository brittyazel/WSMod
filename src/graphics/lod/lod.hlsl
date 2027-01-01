// lod.hlsl - draws the stand-ins on the far land: flat pictures that stand upright and face the camera, and simple
// shapes (see stand_in.h)
//
// Build: tools/build_shaders.py
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lod_sizes.h"
#include "../../platform/game/far_view.hlsl"

Buffer<float4> stand_ins : register(t27); // laid out as WSModStandInDrawn (stand_in.h)
Texture2DArray<float4> pictures : register(t28); // their colors times how much of a pixel they cover, and that
Texture2DArray<float4> small_pictures : register(t29); // the same, counted after those
// in the simple shapes' draw: one after the other, laid out as WSModSimpleShape (simple_shape.h)
Buffer<float4> shapes : register(t28);

static const float SUN_AROUND = 0.3; // the sun lights them a little past the edge of its side
static const float LEAST_COVER = 0.25; // a pixel less of which is covered than this has nothing
static const float FACES_UP = 0.4; // how much a picture's light is that of what faces up, against facing out
static const float COVER = 1.3; // the smaller sizes of a picture are thinner than the model is

struct Pixel {
    float4 position : SV_Position;
    float3 place : TEXCOORD0; // relative to the middle
    float4 picture : TEXCOORD1; // the place on it, and which; and how far across all of a large one it is, 0 to 1
    nointerpolation float3 tint : TEXCOORD2;
    nointerpolation float opacity : TEXCOORD3;
    nointerpolation float2 toward : TEXCOORD4; // from it to the camera, along the ground
};

// Whether the detailed world is before a pixel, or less than so many meters behind it.
bool behind_world(float4 position, float meters) {
    const float depth = world_depth.Load(int3(position.xy, 0));
    return depth < 1 && meters_along(depth) < meters_along(position.z) + meters;
}

// The light on something that faces a way.
//
// place  Where it is, relative to the middle.
float3 light_on(float3 way, float3 place) {
    const float3 normal = in_light(way);
    const float lit = saturate((dot(normal, to_sun.xyz) + SUN_AROUND) / (1 + SUN_AROUND));
    return sky_light(normal) * WSMOD_MATERIAL_SKY + sun.rgb * lit * WSMOD_MATERIAL_SUN * under_clouds(place);
}

// The corners of a picture.
Pixel stand_in_vs(uint id : SV_VertexID, uint number : SV_InstanceID) {
    const float4 foot = stand_ins.Load(number * WSMOD_STAND_IN_ROWS);
    const float4 kind = stand_ins.Load(number * WSMOD_STAND_IN_ROWS + 1);
    const float4 look = stand_ins.Load(number * WSMOD_STAND_IN_ROWS + 2);
    const float2 corner = float2(id % 2, id / 2);
    // where on all of it the corner is, if this is a part
    const uint part = uint(look.a);
    const float2 from = float2((part - 1) % WSMOD_FINE_ACROSS, WSMOD_FINE_ACROSS - 1 - (part - 1) / WSMOD_FINE_ACROSS);
    const float2 whole = part == 0 ? corner : (from + corner) / WSMOD_FINE_ACROSS;
    Pixel result;
    result.toward = normalize(eye.xz - foot.xz);
    const float across = (whole.x * 2 - 1) * kind.x;
    result.place = foot.xyz + float3(result.toward.y * across, whole.y * foot.w, -result.toward.x * across);
    const float4 place = float4(result.place, 1);
    const float along = dot(to_clip[3], place);
    result.position = float4(dot(to_clip[0], place), dot(to_clip[1], place), along * view.z + view.w, along);
    result.picture = float4(corner.x, 1 - corner.y, kind.y, whole.x);
    result.tint = look.rgb;
    result.opacity = kind.z;
    return result;
}

// What a picture has at a pixel, which is left out if that is nothing or behind the detailed world.
float4 picture_at(Pixel pixel) {
    const float2 across = ddx(pixel.picture.xy);
    const float2 down = ddy(pixel.picture.xy);
    [branch] if (behind_world(pixel.position, 0)) {
        discard;
        return 0;
    }
    const float number = round(pixel.picture.z);
    const bool is_small = number >= WSMOD_PICTURES * WSMOD_PICTURE_SIDES;
    const float2 pixels = is_small ? float2(WSMOD_SMALL_WIDTH, WSMOD_SMALL_HEIGHT)
                                   : float2(WSMOD_PICTURE_WIDTH, WSMOD_PICTURE_HEIGHT);
    const float2 rim = 0.5 / pixels; // the sampler wraps around
    const float2 at = clamp(pixel.picture.xy, rim, 1 - rim);
    float4 seen;
    [branch] if (is_small) {
        const float3 place = float3(at, number - WSMOD_PICTURES * WSMOD_PICTURE_SIDES);
        seen = small_pictures.SampleGrad(wrapped_smooth, place, across, down);
    }
    else {
        seen = pictures.SampleGrad(wrapped_smooth, float3(at, number), across, down);
    }
    clip(seen.a - LEAST_COVER);
    return seen;
}

// Leaves out what the next does, and only the depth is written.
void stand_in_depth_ps(Pixel pixel) {
    picture_at(pixel);
}

// A stand-in, lit as something round.
float4 stand_in_ps(Pixel pixel) : SV_Target {
    const float4 seen = picture_at(pixel);
    const float side = pixel.picture.w * 2 - 1;
    const float front = sqrt(saturate(1 - side * side));
    const float3 normal = normalize(float3(pixel.toward.y * side + pixel.toward.x * front, FACES_UP,
                                           -pixel.toward.x * side + pixel.toward.y * front));
    const float3 color = seen.rgb / seen.a * pixel.tint * 2 * light_on(normal, pixel.place);
    return float4(hazy(color, pixel.position, pixel.place, 1), saturate(seen.a * COVER) * pixel.opacity);
}

struct SimplePixel {
    float4 position : SV_Position;
    float3 place : TEXCOORD0; // relative to the middle
    float3 normal : TEXCOORD1; // in the world
    float3 color : TEXCOORD2;
    nointerpolation float opacity : TEXCOORD3;
    nointerpolation float off : TEXCOORD4; // how far the surface can be from the real one's
    nointerpolation float two_sided : TEXCOORD5; // 1 if both sides show
    nointerpolation float most_haze : TEXCOORD6; // hides so much of it at most
    float3 glow : TEXCOORD7; // its own, without any light
};

// Turns a direction as an object is turned.
//
// turn  How: a quaternion.
float3 turned(float4 turn, float3 way) {
    return way + 2 * cross(turn.xyz, cross(turn.xyz, way) + turn.w * way);
}

// What a corner glows by itself, taken apart as simple_shape.c packs it: each number has 8 bits.
float3 corner_glow(float packed) {
    const float steps = WSMOD_CORNER_GLOW_STEPS + 1;
    const float3 roots = float3(floor(packed / (steps * steps)), floor(packed / steps) % steps, packed % steps) /
        WSMOD_CORNER_GLOW_STEPS;
    return roots * roots * WSMOD_CORNER_GLOW_MOST;
}

// The corners of a simple shape.
SimplePixel simple_vs(uint id : SV_VertexID, uint number : SV_InstanceID) {
    const float4 at = stand_ins.Load(number * WSMOD_SIMPLE_DRAWN_ROWS);
    const float4 turn = stand_ins.Load(number * WSMOD_SIMPLE_DRAWN_ROWS + 1);
    const float4 tint = stand_ins.Load(number * WSMOD_SIMPLE_DRAWN_ROWS + 2);
    const float4 kind = stand_ins.Load(number * WSMOD_SIMPLE_DRAWN_ROWS + 3);
    const uint corner = (uint(kind.x) * WSMOD_SIMPLE_TRIANGLES * 3 + id) * WSMOD_SIMPLE_ROWS;
    SimplePixel result;
    const float4 of_shape = shapes.Load(corner);
    result.place = at.xyz + at.w * turned(turn, of_shape.xyz);
    result.two_sided = of_shape.w;
    result.off = kind.y;
    result.most_haze = kind.z;
    const float4 facing = shapes.Load(corner + 1);
    result.normal = turned(turn, facing.xyz);
    result.glow = corner_glow(facing.w) * tint.rgb * 2;
    result.color = shapes.Load(corner + 2).rgb * tint.rgb * 2;
    result.opacity = tint.a;
    const float4 place = float4(result.place, 1);
    const float along = dot(to_clip[3], place);
    result.position = float4(dot(to_clip[0], place), dot(to_clip[1], place), along * view.z + view.w, along);
    return result;
}

// Whether a pixel of a simple shape is left out. The side of a surface that faces in is not drawn, as the game does
// not: at the outline it showed through as dark specks. Where the real one is there already that is seen, not both by
// turns.
//
// clockwise  The corners go around with the clock, as seen: this is the side that faces in.
bool left_out(SimplePixel pixel, bool clockwise) {
    return (clockwise && pixel.two_sided == 0) || behind_world(pixel.position, pixel.off);
}

// Leaves out what the next does, and only the depth is written.
void simple_depth_ps(SimplePixel pixel, bool clockwise : SV_IsFrontFace) {
    if (left_out(pixel, clockwise)) {
        discard;
    }
}

// A simple shape, lit as it lies.
float4 simple_ps(SimplePixel pixel, bool clockwise : SV_IsFrontFace) : SV_Target {
    [branch] if (left_out(pixel, clockwise)) {
        discard;
        return 0;
    }
    const float3 facing = clockwise ? -pixel.normal : pixel.normal;
    const float3 color = pixel.color * light_on(normalize(facing), pixel.place) + glow_drawn(pixel.glow);
    return float4(hazy(color, pixel.position, pixel.place, pixel.most_haze), pixel.opacity);
}
