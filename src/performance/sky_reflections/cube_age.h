// cube_age - whether a sky's cube map is to be drawn anew, by its age. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_REFLECTIONS_CUBE_AGE_H
#define WSMOD_SKY_REFLECTIONS_CUBE_AGE_H

#include <stdint.h>

/// How old a cube map may get, in milliseconds: at ten a second no step could be seen in what it is reflected by.
constexpr uint64_t WSMOD_CUBE_MOST_AGE_MS = 100;

/// Which cube map was drawn last, and when. All 0: none yet.
typedef struct {
    uint64_t sky;
    uint64_t cube;
    uint64_t drawn_ms;
} WSModCubeAge;

/// Call when the game is about to draw a sky into its cube map.
///
/// @param age     What was drawn last; notes this one if it is to be drawn.
/// @param sky     The sky, any number that tells it from others but 0.
/// @param cube    Its cube map, as well: the game makes another when its size is changed.
/// @param now_ms  The time, in milliseconds.
/// @return True if it is to be drawn: it was not the last, or that was too long ago.
[[nodiscard]] bool wsmod_cube_age_due(WSModCubeAge* age, uint64_t sky, uint64_t cube, uint64_t now_ms);

#endif
