// far_glow - how bright things far away that glow by themselves are to be drawn now
//
// `lighting` gives such things a halo close by, and in HDR more light. `lod` draws them far away, where they are parts of
// large dim surfaces and neither would take them for lights, and goes by what is said here. Only for the thread that
// renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_FAR_GLOW_H
#define WSMOD_GAME_FAR_GLOW_H

/// How bright.
typedef struct {
    float times; ///< So many times the light they have by themselves, with what the bloom adds to it.
    float bloom_from; ///< The bloom adds to light brighter than this, ...
    float bloom_strength; ///< ... so much of what is over it.
} WSModFarGlow;

/// Call once a frame, before the next is drawn.
///
/// @param glow  How bright; nullptr: as bright as they are.
void wsmod_far_glow_set(const WSModFarGlow* glow);

/// Call to draw them.
///
/// @return As it was said last; once the light they have if nothing was.
[[nodiscard]] WSModFarGlow wsmod_far_glow();

#endif
