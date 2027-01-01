// autoloot - takes the loot around the player by itself
//
// The game (build 16042) has a key that takes all loot within 30 m, and cash from anywhere ("Vacuum", V). In each
// frame it works out whether there is any that the player may take, and the key's function (FUN_140398400) sends the
// server one message without contents if so; what is given out is up to the server. This calls that function half a
// second after there is something, from the start of the game's own look at its loot (FUN_1405fdfd0), when the answer
// of the last frame still stands. So nothing can be taken that the key would not.
//
// The game shows an icon with the key while there is loot. It is kept from that for loot that is about to be taken
// here, by having the two looks at the loot (FUN_1405fdfd0, and FUN_1403a64f0 for each piece that lies there) say
// there is none. What the interface asks (CanVacuum) is still answered as it is, or it would show how to pick up each
// piece instead. The icon is there without room in the bags, in a group that is left alone, and for what three tries
// did not get.
//
// Not in a group unless the setting says so, as loot that is free for all goes to who is first. Not while the bags
// have fewer empty places than there are items around (in an instance, anywhere in it): the key takes them all, and
// the server sends what does not fit by mail. Cash and pieces for quests need no place. Loot that needs a roll or is
// given out by a master is not offered by the game until that is settled.
//
// Off by default: it plays a small part of the game for the player.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_AUTOLOOT_H
#define WSMOD_AUTOLOOT_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_autoloot_feature;

#endif
