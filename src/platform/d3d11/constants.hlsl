// constants.hlsl - the shader of constants.c: rows of a constant buffer, read as one, into a raw buffer
//
// copy_cs reads `rows` rows of the constant buffer bound as b0 (the game's, with the offset it was bound with),
// from its row `first_row`, and stores each into `copied`. A copy of the buffer itself (CopySubresourceRegion) is not
// reliable: with NVIDIA's "Threaded optimization", copies of the game's constant buffers, which it rewrites many times
// a frame, did not hold what its draws had read. Reading it bound as a constant buffer is how the game's own shaders
// see it, which every driver has to get right.
//
// Compiled ahead of time into constants_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "thread_groups.h"

cbuffer Source : register(b0) {
    float4 source[4096]; // the most a constant buffer binding can show
};

cbuffer Range : register(b1) {
    uint first_row; // the first row read, counted from the binding's first constant
    uint rows; // how many rows are read
    uint2 unused;
};

RWByteAddressBuffer copied : register(u0);

[numthreads(WSMOD_COPY_GROUP_ROWS, 1, 1)]
/// One row of b0, from `first_row`, into `copied` at its place in the copy (16 bytes a row).
///
/// @param i  The row's place in the copy.
void copy_cs(uint i : SV_DispatchThreadID) {
    if (i < rows) {
        copied.Store4(i * 16, asuint(source[first_row + i]));
    }
}
