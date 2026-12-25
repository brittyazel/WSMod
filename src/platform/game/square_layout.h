// square_layout - from a square of the game's land to what stands on it (build 16042)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_SQUARE_LAYOUT_H
#define WSMOD_GAME_SQUARE_LAYOUT_H

#include <stddef.h>

/// Where a square has the lists of what stands on it (a pointer), and those the first link to a prop.
constexpr size_t WSMOD_SQUARE_LISTS = 0x18;
constexpr size_t WSMOD_LISTS_PROPS = 0x30;
/// Where a link has its prop, and the next link (a room's links are the same).
constexpr size_t WSMOD_LINK_PROP = 0x08;
constexpr size_t WSMOD_LINK_NEXT = 0x18;

#endif
