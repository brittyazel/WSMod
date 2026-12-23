// shadow_refit.hlsl - the shadows feature's compute shader: the refit's correction of the shadow-map lookup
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
