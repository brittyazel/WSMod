// map_window_layout - the fields of the game's zone map, its ZoneMapWindow (build 16042)
//
// What more than one part reads (`wide_map`, `map_zoom`), and what lies between.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_MAP_WINDOW_LAYOUT_H
#define WSMOD_GAME_MAP_WINDOW_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

/// The game's own steps of the zoom: CodeEnumDisplayMode.
enum {
    WSMOD_MAP_LEVEL_CLOSEST = 1, ///< SuperPanning
    WSMOD_MAP_LEVEL_PANNING = 2,
    WSMOD_MAP_LEVEL_WHOLE_ZONE = 3,
};

/// How many times larger the game draws the map at WSMOD_MAP_LEVEL_CLOSEST than at WSMOD_MAP_LEVEL_PANNING.
constexpr int32_t WSMOD_MAP_CLOSEST_SCALE = 2;

/// A rectangle in pixels.
typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} WSModMapRectangle;

/// What is used of the window. Places in it count from its own upper left corner.
typedef struct {
    uint8_t unused_0[0x1c];
    uint8_t flags;
    uint8_t unused_1[0x298 - 0x1d];
    uint8_t style;
    uint8_t unused_2[0x2cc - 0x299];
    WSModMapRectangle area; ///< The window's own.
    uint8_t unused_3[0x400 - 0x2dc];
    int32_t is_changed; ///< Has the regions and their names laid out anew.
    uint8_t unused_4[0x480 - 0x404];
    void* zone; ///< The zone shown.
    uint8_t unused_5[0x4c4 - 0x488];
    int32_t is_held; ///< Whether the mouse has hold of the map.
    int32_t was_moved; ///< Whether the player moved the map: it no longer follows the character.
    uint8_t unused_6[0x4e0 - 0x4cc];
    float scroll[4]; ///< How many of the map's pixels are left of the window, and above; the others are 0.
    int32_t level; ///< The step of the zoom: WSMOD_MAP_LEVEL_CLOSEST and so on.
    int32_t closest_level; ///< The first that it may have.
} WSModMapWindow;

static_assert(offsetof(WSModMapWindow, flags) == 0x1c && offsetof(WSModMapWindow, style) == 0x298);
static_assert(offsetof(WSModMapWindow, area) == 0x2cc && offsetof(WSModMapWindow, is_changed) == 0x400);
static_assert(offsetof(WSModMapWindow, zone) == 0x480 && offsetof(WSModMapWindow, is_held) == 0x4c4);
static_assert(offsetof(WSModMapWindow, was_moved) == 0x4c8 && offsetof(WSModMapWindow, scroll) == 0x4e0);
static_assert(offsetof(WSModMapWindow, level) == 0x4f0 && offsetof(WSModMapWindow, closest_level) == 0x4f4);

#endif
