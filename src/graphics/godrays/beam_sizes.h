// beam_sizes - the sizes of the pictures the beams are worked out in
//
// Read by the C code and by the shaders alike, so that neither has a copy of its own: only #defines and comments. After
// a change run tools/build_shaders.py; a test compares the compiled shaders with what they were made from.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GODRAYS_BEAM_SIZES_H
#define WSMOD_GODRAYS_BEAM_SIZES_H

/// march_ps works out one pixel for so many of the picture's, each way.
#define WSMOD_BEAM_PIXELS 2
/// And one of the soft copy's is so many of those, each way.
#define WSMOD_BEAM_SHRINK 8

#endif
