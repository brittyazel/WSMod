// square_layout - the squares of ground a scene has, and from one to what stands on it (build 16042)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_SQUARE_LAYOUT_H
#define WSMOD_GAME_SQUARE_LAYOUT_H

#include <stddef.h>

/// Where a scene has the first of the squares it lists for a view (a pointer), and a square the next one.
constexpr size_t WSMOD_SCENE_SQUARES = 0x920;
constexpr size_t WSMOD_SQUARE_NEXT = 0x590;
/// A square's column, from the west, and after it its row, from the north (two int32_t): WSMOD_GROUND_MIDDLE begins in
/// the middle of the world.
constexpr size_t WSMOD_SQUARE_COLUMN = 0x08;
constexpr size_t WSMOD_SQUARE_ROW = 0x0c;

/// Where a square has the lists of what stands on it (a pointer), and those the first link to a prop.
constexpr size_t WSMOD_SQUARE_LISTS = 0x18;
constexpr size_t WSMOD_LISTS_PROPS = 0x30;
/// Where a link has its prop, and the next link (a room's links are the same).
constexpr size_t WSMOD_LINK_PROP = 0x08;
constexpr size_t WSMOD_LINK_NEXT = 0x18;

#endif
