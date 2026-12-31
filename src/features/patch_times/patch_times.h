// patch_times - lets the game start whatever the dates of its patch files are
//
// Patch\Patch.index holds a record of each other index file in Patch\: its size, the time it was last written, and the
// SHA-1 of what is in it. As the game starts it compares each index file it needs with its record (FUN_1401ba2a0). For
// one that differs, by more than two seconds if it is the time, it starts the old launcher, WildStar.exe, and ends. The
// launcher then looks for a patch server that is gone: "Patch failed. Failed to connect to patch server. (a02f0067)".
// A copy of the game that did not keep the files' times could not be played at all.
//
// The time says nothing that the SHA-1 does not say better, and the game works that out in any case, over the whole
// file. So this takes out the comparison of the times alone: a file that is damaged or of another version is still
// found by its size or its SHA-1. The files are not touched.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PATCH_TIMES_H
#define WSMOD_PATCH_TIMES_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_patch_times_feature;

#endif
