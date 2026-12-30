// cube_age.c - see cube_age.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cube_age.h"

/// One is remembered: with two skies by turns, each is drawn every time, as the game does.
bool wsmod_cube_age_due(WSModCubeAge* age, const uint64_t sky, const uint64_t cube, const uint64_t now_ms) {
    const bool the_last = sky == age->sky && cube == age->cube;
    if (the_last && now_ms - age->drawn_ms < WSMOD_CUBE_MOST_AGE_MS) {
        return false;
    }
    age->sky = sky;
    age->cube = cube;
    age->drawn_ms = now_ms;
    return true;
}
