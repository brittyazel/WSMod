// kept_sets - what does not get all of a raised density (kept_lists): roads stay at the game's own, sets of solid
// things and those that hide the ground at their cap; and the angles of plants that all face one way (turned_plants)
//
// More tries per square mean more plants on every ground texture of it. A try's plant grows with the chance its set's
// density has against the square's highest, so a set given a lower density ends up with fewer: with the density raised
// 3 times, a third of its own gives as many as in the game. The densities are read from the sets as a square's job is
// started (FUN_140381300, build 16042, main thread); this lowers those of the square's roads, and those of the sets
// that have a cap, for that call only.
//
// The same hook gives those plants their angles before the job reads them, at any density.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_KEPT_SETS_H
#define WSMOD_FOLIAGE_KEPT_SETS_H

/// Call once at start-up: hooks the start of a square's job.
///
/// @return False if the game's code is not the build this knows or cannot be hooked (logged): the density must then
///         stay the game's.
[[nodiscard]] bool wsmod_kept_sets_start();

#endif
