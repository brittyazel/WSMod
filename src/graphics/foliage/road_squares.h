// road_squares - roads keep the game's number of plants when the density is raised
//
// More tries per square mean more plants on every ground texture of it. A try's plant grows with the chance its set's
// density has against the square's highest, so a road's set, given a density lower by the same factor, ends up with as
// many plants as in the game. The densities are read from the sets as a square's job is started (FUN_140381300, build
// 16042, main thread); this lowers those of the square's roads for that call only.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_ROAD_SQUARES_H
#define WSMOD_FOLIAGE_ROAD_SQUARES_H

/// Call once at start-up: hooks the start of a square's job.
///
/// @return False if the game's code is not the build this knows or cannot be hooked (logged): the density must then
///         stay the game's.
[[nodiscard]] bool wsmod_road_squares_start();

#endif
