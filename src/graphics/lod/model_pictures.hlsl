// model_pictures.hlsl - draws a model's shape into its picture from one side (see model_pictures.h)
//
// Build: tools/build_shaders.py
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lod_sizes.h"

cbuffer Picture : register(b11) { // laid out as PictureConstants (model_pictures.c)
    float4 toward; // from the model to whoever looks, upright
    float4 reach; // how low the model is, how high above that it reaches, and how far to the side
    float4 holes; // for each layer 1 if it has holes
    float4 part; // x: how many times larger than its target the picture is; yz: which part of it is drawn
};

Buffer<float4> points : register(t20); // laid out as WSModModelPoint (model_shape.h)
Texture2D<float4> layers[WSMOD_MODEL_LAYERS] : register(t21);
SamplerState wrapped : register(s14);

struct Pixel {
    float4 position : SV_Position;
    float2 picture : TEXCOORD0;
    float3 color : TEXCOORD1;
    float4 shares : TEXCOORD2;
};

// A point of the shape. The nearest is that furthest toward whoever looks.
Pixel picture_vs(uint id : SV_VertexID) {
    const float4 first = points.Load(id * WSMOD_MODEL_POINT_ROWS);
    const float4 second = points.Load(id * WSMOD_MODEL_POINT_ROWS + 1);
    const float across = dot(first.xz, float2(toward.z, -toward.x)) / reach.z;
    const float nearer = dot(first.xz, toward.xz) / reach.z;
    Pixel result;
    const float2 whole = float2(across, (first.y - reach.x) / reach.y * 2 - 1);
    result.position = float4(whole * part.x + part.yz, 0.5 - 0.49 * nearer, 1);
    result.picture = float2(first.w, second.x);
    result.color = second.yzw;
    result.shares = points.Load(id * WSMOD_MODEL_POINT_ROWS + 2);
    return result;
}

// Its colour, whole or not there: the smaller sizes make shares of that.
float4 picture_ps(Pixel pixel) : SV_Target {
    float4 color = 0;
    [unroll] for (int i = 0; i < WSMOD_MODEL_LAYERS; i++) {
        const float4 layer = layers[i].Sample(wrapped, pixel.picture);
        color += float4(layer.rgb, holes[i] > 0 ? layer.a : 1) * pixel.shares[i];
    }
    clip(color.a - 0.5);
    return float4(color.rgb * pixel.color * 2, 1);
}
