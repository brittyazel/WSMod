// wide_map - the zone map fills a wide window when zoomed all the way in
//
// The game draws the map of a zone 2048 pixels wide (less for a zone that is not square), and twice as large in the
// closest zoom (ZoneMapWindow.CodeEnumDisplayMode.SuperPanning). FUN_14052b440 (build 16042) says where in its window
// the map goes: in the middle where the window is larger than the map, else all over the window. It takes the size
// without the doubling, though, so in the closest zoom a window of more than 2048 pixels has black bars beside a map
// that goes on under them, with its markers showing there.
//
// Here that place is worked out with the doubled size. The drawing, the markers, the mouse, and the limits of scrolling
// all ask the same function, and the limits count on the doubled size already. One step further out the whole map is
// 2048 pixels and stays so, with bars around it in a larger window.
//
// On by default.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WIDE_MAP_H
#define WSMOD_WIDE_MAP_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_wide_map_feature;

#endif
