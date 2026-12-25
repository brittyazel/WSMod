// occlusion_cull.hlsl - the shader of depth_readback.c: the scene's depth buffer shrunk to a grid of cells
//
// reduce_cs writes, for each cell of `cell` by `cell` pixels, the nearest and the farthest value of the depth buffer
// in it (the smallest and the largest: which is near depends on the game's projection, which the CPU works out). The
// CPU reads the grid back a few frames later (occlusion_map.c).
//
// Compiled ahead of time into occlusion_cull_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../platform/d3d11/thread_groups.h"

Texture2D<float> depth : register(t0);

cbuffer Grid : register(b0) {
    uint2 depth_size; // the depth buffer's width and height, in pixels
    uint2 cells_size; // the grid's width and height, in cells
    uint cell; // a cell's side, in pixels
    uint3 unused;
};

RWTexture2D<float2> cells : register(u0);

[numthreads(WSMOD_REDUCE_GROUP_CELLS, WSMOD_REDUCE_GROUP_CELLS, 1)]
/// One cell: the smallest and largest depth of its pixels (those inside the depth buffer).
///
/// @param id  The cell's column and row.
void reduce_cs(uint3 id : SV_DispatchThreadID) {
    if (id.x >= cells_size.x || id.y >= cells_size.y) {
        return;
    }
    const uint2 first = id.xy * cell;
    const uint2 last = min(first + cell, depth_size);
    float smallest = 1.0e30;
    float largest = -1.0e30;
    for (uint y = first.y; y < last.y; y++) {
        for (uint x = first.x; x < last.x; x++) {
            const float value = depth.Load(int3(x, y, 0));
            smallest = min(smallest, value);
            largest = max(largest, value);
        }
    }
    cells[id.xy] = float2(smallest, largest);
}
