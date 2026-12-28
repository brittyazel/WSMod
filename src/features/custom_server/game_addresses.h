// game_addresses - gives the game its web addresses in place of those it came with
//
// The game keeps most of them in a row of its RealmDataCenter table, which it looks up once as it starts and then
// reads each time it needs an address (build 16042): the login servers, the page of three buttons in the store and at
// the login, that page's twin for a game started by Steam, and the banners. Each is a pointer to a text, so it is
// pointed at one of ours. An empty text is right for "none"; a pointer to nothing would crash the game.
//
// The address for crash reports is in the program. Before the game takes that it looks into a place of its own for
// another one, which nothing in the game ever fills: ours is written there. For none it has a flag of its own, which
// nothing in it sets either: the reports are then still written to the folder Errors, but not sent.
//
// The two buttons in the store do not simply open their page: they first ask the login server for a token that signs
// the player in there, and without an answer they do nothing. A server has no such pages. So they open the page at
// once.
//
// For a row that is not in the table the game has an error window of its own, "Invalid RealmDataCenterId", and sends a
// crash report. The player is told which setting it is instead, and the game ended.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_GAME_ADDRESSES_H
#define WSMOD_CUSTOM_SERVER_GAME_ADDRESSES_H

#include "addresses.h"

/// Call once, before the game's own code runs, to have it use these addresses. If its code is not the build this knows,
/// that is logged and what is not known stays as it is.
///
/// @param addresses  The addresses; copied.
void wsmod_game_addresses_give(const WSModServerAddresses* addresses);

#endif
