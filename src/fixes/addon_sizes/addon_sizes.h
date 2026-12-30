// addon_sizes - asking how much memory an addon takes no longer crashes the game
//
// Apollo.GetAddonInfo says how much memory an addon takes, for which the game goes through all of its tables, and
// Apollo.GetObjectSize does so for one value. Both use FUN_1401342e0 (build 16042), which goes through a table with
// Lua's lua_next. By a mistake it has that always look in the second place from the top of Lua's stack, which is right
// only for a table that was on top. A table used as a key is not: its value is above it, and is taken for the table. A
// number, a boolean, a string, or a function there crashes the game (WildStar64+0x5ba85 or +0x5baa7), so an addon with
// a set of tables ({[window] = true}) is enough. If the value is a table there is no crash, but what the key holds is
// not counted. GetObjectSize does the same if it is given a second value.
//
// Here a table that is not on top is measured by a copy put on top (a reference: the table itself is not copied), so
// the game's own way is right for it, and it is counted. The game's Options screen has a function of its own
// (OptionsScreen.GetAddonInfo) that measures nothing.
//
// On by default.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ADDON_SIZES_H
#define WSMOD_ADDON_SIZES_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_addon_sizes_feature;

#endif
