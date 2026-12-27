// kept_sets - what does not get all of a raised density (kept_lists): roads stay at the game's own, sets of solid
// things and those that hide the ground at their cap
//
// More tries per square mean more plants on every ground texture of it. A try's plant grows with the chance its set's
// density has against the square's highest, so a set given a lower density ends up with fewer: with the density raised
// 3 times, a third of its own gives as many as in the game. The densities are read from the sets as a square's job is
// started (FUN_140381300, build 16042, main thread); this lowers those of the square's roads, and those of the sets
// that have a cap, for that call only.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_KEPT_SETS_H
#define WSMOD_FOLIAGE_KEPT_SETS_H

#include "plant_layout.h"

#include <stddef.h>
#include <stdint.h>

/// A plant set's density, to be put back.
typedef struct {
    float* density;
    float was;
} WSModLoweredDensity;

/// Call on the main thread before a square's job is started: lowers the density of the plant sets of its roads to the
/// game's, and of its other sets to their caps.
///
/// @param square      The square of ground.
/// @param sixteenths  The density everything else gets, in sixteenths of the game's.
/// @param lowered     Receives what was lowered.
/// @return How many.
[[nodiscard]] size_t wsmod_kept_sets_lower(const uint8_t* square, uint32_t sixteenths,
                                           WSModLoweredDensity lowered[WSMOD_SQUARE_SETS]);

/// Call after it, to put them back.
///
/// @param lowered  What wsmod_kept_sets_lower gave.
/// @param count    How many.
void wsmod_kept_sets_put_back(const WSModLoweredDensity* lowered, size_t count);

#endif
