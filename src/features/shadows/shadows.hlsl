// shadows.hlsl - the shader of the shadows feature: corrects the lighting's shadow-map lookup for the zoomed map
//
// The shadow map is rendered through a viewport `scale` times its size, placed so that what is near the camera fills
// it: texel t becomes scale * (t - centre) + 2048. The lighting finds a point's place in the map as
// uv = dot(cb1[11 or 12], view-space position), so the same change to the map is the same change to those two rows:
// each times `scale`, plus `offset` (0.5 - scale * the centre's uv) on its constant. This copies the game's cb1
// (rows 0-14, bound as b0) with those two rows changed, and, with `fade` above 0, cb1[14].w (how far the shadow
// reaches) replaced, into a buffer that is then copied into the constant buffer the lighting draw is given instead.
//
// probe_cs measures how far the camera is from what it looks at: the distance to the scene at points of a small
// window around the middle of the screen (where a third-person camera has the character), from the lighting's depth
// (t0) and its camera constants (b0, cb0[0..2]: pixel to uv, uv to view ray, depth to distance; see ssao.hlsl).
// Each point's distance goes into `distances`, or -1 where there is only sky.
//
// Compiled ahead of time into shadows_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

cbuffer Game : register(b0) {
    float4 rows[15];
};

cbuffer Zoom : register(b1) {
    float scale;
    float offset_u;
    float offset_v;
    float fade; // cb1[14].w to use, or 0 to keep the game's
};

RWByteAddressBuffer result : register(u0);

[numthreads(15, 1, 1)]
void refit_cs(uint i : SV_GroupThreadID) {
    float4 row = rows[i];
    if (i == 11) {
        row *= scale;
        row.w += offset_u;
    }
    else if (i == 12) {
        row *= scale;
        row.w += offset_v;
    }
    else if (i == 14 && fade > 0) {
        row.w = fade;
    }
    result.Store4(i * 16, asuint(row));
}

cbuffer Camera : register(b0) {
    float4 screen_to_uv;
    float4 uv_to_ray;
    float4 linearize;
};

Texture2D<float> depth_texture : register(t0);
RWByteAddressBuffer distances : register(u0);

// PROBE_SIDE x PROBE_SIDE points, PROBE_STEP of the screen's height apart, around its middle
#define PROBE_SIDE 7
#define PROBE_STEP 0.012

[numthreads(PROBE_SIDE * PROBE_SIDE, 1, 1)]
void probe_cs(uint i : SV_GroupThreadID) {
    uint2 size;
    depth_texture.GetDimensions(size.x, size.y);
    const int2 grid = int2(i % PROBE_SIDE, i / PROBE_SIDE) - PROBE_SIDE / 2;
    const float2 pixel = floor(float2(size) * 0.5 + float2(grid) * (float)size.y * PROBE_STEP) + 0.5;
    const float depth = depth_texture.Load(int3(int2(pixel), 0));
    float distance = -1;
    if (depth < 1) {
        const float along = linearize.x / (depth * linearize.y + linearize.z);
        const float2 uv = (pixel - 0.5) * screen_to_uv.xy + screen_to_uv.zw;
        distance = length(float3((uv * uv_to_ray.xy + uv_to_ray.zw) * along, along));
    }
    distances.Store(i * 4, asuint(distance));
}
