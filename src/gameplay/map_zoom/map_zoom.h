// map_zoom - the zone map zooms in small steps, and toward the mouse
//
// The game's zone map (its ZoneMapWindow, build 16042) has a few fixed sizes that the wheel steps through
// (CodeEnumDisplayMode): the whole zone, 2048 pixels, and 4096, then the continent the other way. Each step also puts
// what was under the mouse into the middle of the window. Here the wheel goes from the whole zone to three times the
// size of its picture in steps of a quarter, gliding from one to the next, and what is under the mouse stays there.
//
// All that the game works out for the map (its drawing, markers, regions, the mouse, how far it scrolls) goes by two
// small functions: how much land a pixel shows (FUN_14052b130) and how large the map is (FUN_14052b810). Those give
// what they do for the zoom wanted. The one thing that has to be told apart is the picture: which part of it is drawn
// is turned back into pixels of its own (FUN_140286880), and the two functions that hand the shader its numbers get the
// game's own sizes.
//
// The game's own steps are still there beneath, for its interface asks for them: they decide which markers are shown,
// and the buttons + and - go from one to the next. They are changed by the game's own handler of the wheel, which also
// tells the interface.
//
// The interface also asks whether a map is larger than its window (CanZoomZone), and locks the zoom if not. By the
// game's sizes that is so on a 4K screen, so the answer is always yes here.
//
// On by default. In the closest level the game puts the map in the wrong place on a wide screen, which wide_map mends.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_MAP_ZOOM_H
#define WSMOD_MAP_ZOOM_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_map_zoom_feature;

#endif
