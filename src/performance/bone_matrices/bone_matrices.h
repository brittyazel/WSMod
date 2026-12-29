// bone_matrices - the characters' bones get their matrices without the processor waiting
//
// For every bone of every pose the game works out a matrix from its turn, size, and place (FUN_1402f13d0, build 16042,
// on the job system's threads and the main one). The sums are few, but it writes the numbers to memory one by one and
// reads them back four at a time. A processor hands a number just written on to a read only if one write covers the
// whole read, so it waits there, four times a bone: 81% of the function's time went to it, 2.1 ms a frame over all
// threads in a city crowd (2026-12-25), 0.24 of it on the main thread. Here the function is replaced by one that keeps
// them in registers (bone_matrix): 4 ns a bone against 24, timed outside the game, the results the same to the last
// bit. That is about 0.14 ms a frame of the main thread's by a profile, too little to show in frames a second.
//
// 229 of the game's functions do the same somewhere; no other costs anything to speak of in that crowd.
//
// Experimental, on by default. The file wsmod\bone_matrices_off turns it off while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_BONE_MATRICES_H
#define WSMOD_BONE_MATRICES_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_bone_matrices_feature;

#endif
