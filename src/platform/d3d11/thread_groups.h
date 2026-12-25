// thread_groups - how much one thread group of each compute shader works on
//
// Read by the C code, which starts so many groups, and by the shaders alike: only #defines and comments. After a change
// run tools/build_shaders.py; a test compares the compiled shaders with what they were made from.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_THREAD_GROUPS_H
#define WSMOD_D3D11_THREAD_GROUPS_H

/// Rows of a constant buffer that copy_cs (constants) copies.
#define WSMOD_COPY_GROUP_ROWS 64
/// Pixels, each way, that clip_cs (lighting) counts.
#define WSMOD_CLIP_GROUP_PIXELS 16
/// Cells, each way, that reduce_cs (occlusion_cull) works out.
#define WSMOD_REDUCE_GROUP_CELLS 8

#endif
