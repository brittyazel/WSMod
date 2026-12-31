// item_icons - gear has an icon that shows what is worn
//
// What a piece of armor looks like and what its icon shows are set apart in the game's tables (in Item2, or for the
// items without either in ItemDisplaySourceEntry), and for ordinary gear the two often have nothing to do with each
// other. The game puts both into what it keeps of an item when it first meets it: the look first, and the icon in
// FUN_140444f60 (build 16042), which every item goes through. This has that function done, then changes the icon if
// correct_icons knows the one that shows the look, or else close_match_icons one of the same kind. The look itself is
// never changed.
//
// The game's own data and its files stay as they are; an item is only told the name of another of the game's icons.
//
// On by default.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ITEM_ICONS_H
#define WSMOD_ITEM_ICONS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_item_icons_feature;

#endif
