// shadow_refit.hlsl - the compute shaders of the shadows feature: the refit's correction of the shadow-map lookup, and
// the camera probe
//
// The shadow map is rendered through a viewport `scale` times its size, placed so that what is near the camera fills
// it: texel t becomes scale * (t - centre) + half the map's size. The lighting finds a point's place in the map as
// uv = dot(cb1[11 or 12], view-space position), so the same change to the map is the same change to those two rows:
// each times `scale`, plus `offset` (0.5 - scale * the centre's uv) on its constant. refit_cs copies the game's cb1
// (rows 0-14, bound as b0) with those two rows changed, and, with `fade` above 0, cb1[14].w (how far the shadow
// reaches) replaced, into `result`; and the same again into `unshadowed` with cb1[14].w so large that the game's
// shader leaves its own lookup out (see shadow_filter.hlsl). Each is then copied into a constant buffer a lighting draw
// is given instead of the game's.
//
// probe_cs measures how far the camera is from what it looks at: the distance to the scene at points of a small
// window around the middle of the screen (where a third-person camera has the character), from the lighting's depth
// (t0) and its camera constants (b0, cb0[0..2]: pixel to uv, uv to view ray, depth to distance; see ssao.hlsl).
// Each point's distance goes into `distances`, or -1 where there is only sky.
//
// The shadow filter's shaders are in shadow_filter.hlsl.
//
// Compiled ahead of time into shadow_refit_shaders.h by tools/build_shaders.py.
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
RWByteAddressBuffer unshadowed : register(u1);

// cb1[14].w for the draws whose shadow filter_ps has worked out: the fade reaches 1 a millimetre from the camera
#define NO_LOOKUP 1.0e6

[numthreads(15, 1, 1)]
/// One row of the game's cb1 (b0) into `result` and `unshadowed`: rows 11 and 12 times `scale` plus their offset,
/// row 14's .w set to `fade` when it is above 0 (and to NO_LOOKUP in `unshadowed`); the others as they are.
///
/// @param i  The row, 0-14.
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
    if (i == 14) {
        row.w = NO_LOOKUP;
    }
    unshadowed.Store4(i * 16, asuint(row));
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
/// One point of the probe's grid: the distance from the camera to the scene there, in metres, into `distances`, or -1
/// where the depth is the sky's.
///
/// @param i  The point, row after row of PROBE_SIDE.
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
