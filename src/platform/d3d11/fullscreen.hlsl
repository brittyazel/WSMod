// fullscreen.hlsl - the vertex shader of fullscreen.c: one triangle that covers the screen
//
// Drawn with three vertices and no vertex buffer: each corner comes from the vertex number alone. The pixel shaders
// drawn with it take SV_Position only. vs_4_0, so it runs on every device the graphics features' pixel shaders run on.
//
// Compiled ahead of time into fullscreen_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

// one triangle that covers the screen, from the vertex number alone (no vertex buffer)
//
// @param id  The vertex number, 0-2.
// @return The corner's clip-space position.
float4 fullscreen_vs(uint id : SV_VertexID) : SV_Position {
    const float2 corner = float2((id << 1) & 2, id & 2);
    return float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
}
