// road_textures - which of the game's ground textures are roads and floors
//
// Some of them grow a few weeds and pebbles of their own (WorldLayer.tbl). Those are to stay as few as they are.
// Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_ROAD_TEXTURES_H
#define WSMOD_FOLIAGE_ROAD_TEXTURES_H

#include <stdint.h>

/// Call to find out whether a ground texture is a road or a floor that grows something.
///
/// @param layer_id  Its number in WorldLayer.tbl.
/// @return True if so.
[[nodiscard]] bool wsmod_road_texture(uint32_t layer_id);

#endif
