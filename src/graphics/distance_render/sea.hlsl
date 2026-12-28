// sea.hlsl - the sea behind the view distance (see far_sea.h and sea_drawing.h)
//
// It is a plane, so where the way through a pixel meets it is worked out, and looked up whether there is sea. Drawn
// cell by cell it was wrong: seen from far away a cell is less than a pixel high, and the depth of so flat a triangle
// comes out at random.
//
// Its surface is the game's: OceanPS (build 16042) draws it, and only the corners are made here.
//
// Build: tools/build_shaders.py
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sea_sizes.h"
#include "../../platform/game/far_view.hlsl"

cbuffer Sea : register(b10) {
    float4 first_cell; // xy: the first cell's north-west corner, relative to the middle; z: what kind of water it is
    float4 shares_place; // OceanPS reads the shares of the waves at the place it is given times xy, plus zw
};

cbuffer Game : register(b0) { // as OceanVS has it
    float4 to_view[3]; // from the world to the camera's space, whose z is behind it
    float4 to_screen[4];
};

Texture2D<uint> cells : register(t17); // sea_map's
Texture2D<float> land_depth : register(t18); // of all that is drawn behind the view distance, the sea too

static const float DEEP_M = 3000;
static const float SAME_DEPTH = 4e-7; // some steps of a depth: so far apart two of the same place can be

// How far along the view the sea is at a pixel, in metres; 0: there is none. The game's viewport starts half a pixel
// further in, so what it draws at a pixel is what would be half a pixel up and to the left: near the horizon that is
// more than the 1 in 100 by which OceanPS lets the two differ.
float sea_along(float4 position) {
    const float2 clip_place = (position.xy - 0.5) * screen.xy * float2(2, -2) + float2(-1, 1);
    const float3 way = axes[0].xyz * clip_place.x * view.x + axes[1].xyz * clip_place.y * view.y + axes[2].xyz;
    const float down = eye.y + middle.y - WSMOD_SEA_LEVEL_M;
    const float along = down / max(-way.y, 1e-6);
    const float2 at = eye.xz + along * way.xz;
    const float2 cell = floor((at - first_cell.xy) / WSMOD_GROUND_SQUARE_M);
    if (way.y >= 0 || along > WSMOD_SEA_END_M || any(cell < 0) || any(cell >= WSMOD_SEA_CELLS_ACROSS)) {
        return 0;
    }
    return cells.Load(int3(int2(cell), 0)) == 1 ? along : 0;
}

// Its depth, as the detailed world's.
float depth_of(float along) {
    return view.z + view.w / along;
}

// What OceanDepthPS gives.
struct Distances {
    float4 water : SV_Target0; // x: how much there is behind the surface, in metres; y: which way the shore is
    float4 surface : SV_Target1; // x: how far along the view it is, in metres; y: what kind of water
    float depth : SV_Depth;
};

Distances sea_distance_ps(float4 position : SV_Position) {
    const float along = sea_along(position);
    if (along <= 0) {
        discard;
    }
    Distances result;
    result.water = float4(DEEP_M, 0, 0, 0);
    result.surface = float4(along, first_cell.z, 0, 0);
    result.depth = depth_of(max(along, 0.001));
    return result;
}

// The sea among the far land.
float sea_land_ps(float4 position : SV_Position) : SV_Depth {
    const float along = sea_along(position);
    if (along <= 0) {
        discard;
    }
    return depth_of(max(along, 0.001));
}

// Keeps the pixels where the far land, or what stands on it, is in front of the sea.
void sea_hidden_ps(float4 position : SV_Position) {
    const float along = sea_along(position);
    if (along <= 0 || land_depth.Load(int3(position.xy, 0)) > depth_of(max(along, 0.001)) - SAME_DEPTH) {
        discard;
    }
}

// What OceanVS gives OceanPS.
struct SurfacePixel {
    float4 position : SV_Position;
    float4 at : TEXCOORD0; // xy: where in a cell, zw: in the world
    float4 up : TEXCOORD1; // xyz: the world's axes in the camera's space; w: how far along the view it is, in metres
    float4 east : TEXCOORD2;
    float4 south : TEXCOORD3;
    float4 seen : TEXCOORD4;
};

// The whole plane as one square around the player. OceanPS leaves out what is not where the picture of its distance
// says.
SurfacePixel sea_surface_vs(uint corner : SV_VertexID) {
    const float2 side = float2(corner % 2, corner / 2) * 2 - 1;
    const float2 at = middle.xz + side * 2 * WSMOD_SEA_END_M;
    const float4 place = float4(at.x, WSMOD_SEA_LEVEL_M, at.y, 1);
    const float4 seen = float4(dot(to_view[0], place), dot(to_view[1], place), dot(to_view[2], place), 1);
    const float3 x = float3(to_view[0].x, to_view[1].x, to_view[2].x);
    const float3 up = float3(to_view[0].y, to_view[1].y, to_view[2].y);
    const float3 z = float3(to_view[0].z, to_view[1].z, to_view[2].z);
    SurfacePixel result;
    result.position = float4(dot(to_screen[0], seen), dot(to_screen[1], seen), dot(to_screen[2], seen),
                             dot(to_screen[3], seen));
    // where on the map of how much there is of each kind of wave (sea_map), in place of where in a cell. The game has
    // the shares of many cells on one picture, and OceanPS goes from the cell to its part of that: undone beforehand
    const float2 on_map = (at - middle.xz - first_cell.xy) / (WSMOD_SEA_CELLS_ACROSS * WSMOD_GROUND_SQUARE_M);
    result.at = float4((on_map - shares_place.zw) / shares_place.xy, at);
    result.up = float4(up, -seen.z);
    result.east = float4(normalize(cross(up, z)), 0);
    result.south = float4(normalize(cross(x, up)), 0);
    result.seen = float4(seen.xyz, 0);
    return result;
}
