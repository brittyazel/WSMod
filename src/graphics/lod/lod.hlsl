// lod.hlsl - draws the stand-ins on the far land: flat pictures that stand upright and face the camera (see stand_in.h)
//
// Build: tools/build_shaders.py
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lod_sizes.h"
#include "../../platform/game/far_view.hlsl"

Buffer<float4> stand_ins : register(t27); // laid out as WSModStandInDrawn (stand_in.h)
Texture2DArray<float4> pictures : register(t28); // their colours times how much of a pixel they cover, and that

static const float SUN_AROUND = 0.3; // the sun lights them a little past the edge of its side
static const float LEAST_COVER = 0.25; // a pixel less of which is covered than this has nothing
static const float COVER = 1.3; // the smaller sizes of a picture are thinner than the model is

struct Pixel {
    float4 position : SV_Position;
    float3 place : TEXCOORD0; // relative to the middle
    float3 picture : TEXCOORD1; // the place on it, and which
    nointerpolation float3 tint : TEXCOORD2;
    nointerpolation float2 kind : TEXCOORD3; // its opacity, and how much it faces up
    nointerpolation float2 toward : TEXCOORD4; // from it to the camera, along the ground
};

// The corners of a picture.
Pixel stand_in_vs(uint id : SV_VertexID, uint number : SV_InstanceID) {
    const float4 foot = stand_ins.Load(number * WSMOD_STAND_IN_ROWS);
    const float4 kind = stand_ins.Load(number * WSMOD_STAND_IN_ROWS + 1);
    const float2 corner = float2(id % 2, id / 2);
    Pixel result;
    result.toward = normalize(eye.xz - foot.xz);
    const float across = (corner.x * 2 - 1) * kind.x;
    result.place = foot.xyz + float3(result.toward.y * across, corner.y * foot.w, -result.toward.x * across);
    const float4 place = float4(result.place, 1);
    const float along = dot(to_clip[3], place);
    result.position = float4(dot(to_clip[0], place), dot(to_clip[1], place), along * view.z + view.w, along);
    result.picture = float3(corner.x, 1 - corner.y, kind.y);
    result.tint = stand_ins.Load(number * WSMOD_STAND_IN_ROWS + 2).rgb;
    result.kind = kind.zw;
    return result;
}

// A stand-in, lit as something round.
float4 stand_in_ps(Pixel pixel) : SV_Target {
    const float2 across = ddx(pixel.picture.xy);
    const float2 down = ddy(pixel.picture.xy);
    const float depth = world_depth.Load(int3(pixel.position.xy, 0));
    [branch] if (depth < 1 && metres_along(depth) < metres_along(pixel.position.z)) { // behind the detailed world
        discard;
        return 0;
    }
    const float2 rim = 0.5 / float2(WSMOD_PICTURE_WIDTH, WSMOD_PICTURE_HEIGHT); // the sampler wraps round
    const float3 at = float3(clamp(pixel.picture.xy, rim, 1 - rim), pixel.picture.z);
    const float4 seen = pictures.SampleGrad(wrapped_smooth, at, across, down);
    clip(seen.a - LEAST_COVER);

    const float side = pixel.picture.x * 2 - 1;
    const float front = sqrt(saturate(1 - side * side));
    const float3 normal = in_light(normalize(float3(pixel.toward.y * side + pixel.toward.x * front, pixel.kind.y,
                                                    -pixel.toward.x * side + pixel.toward.y * front)));
    const float lit = saturate((dot(normal, to_sun.xyz) + SUN_AROUND) / (1 + SUN_AROUND));
    const float3 light = sky_light(normal) * WSMOD_MATERIAL_SKY + sun.rgb * lit * WSMOD_MATERIAL_SUN;
    const float3 color = seen.rgb / seen.a * pixel.tint * 2 * light;
    const float left = land_left(length(pixel.place.xz));
    return float4(hazy(color, pixel.position, pixel.place), saturate(seen.a * COVER) * pixel.kind.x * left);
}
