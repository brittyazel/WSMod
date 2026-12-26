// stand_in_drawing - draws the stand-ins on the far land, all in one draw (lod.hlsl)
//
// Only on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_STAND_IN_DRAWING_H
#define WSMOD_LOD_STAND_IN_DRAWING_H

#include "stand_in.h"

#include "../../platform/game/far_view.h"

/// Call once, when the game has made its device.
///
/// @param device  The device.
/// @return False if something cannot be made (logged).
[[nodiscard]] bool wsmod_stand_in_drawing_init(ID3D11Device* device);

/// Call from the feature's WSModFarDraw to draw them.
///
/// @param view   What they are drawn on.
/// @param drawn  Them.
/// @param count  How many; at least 1, at most WSMOD_MOST_STAND_INS (stand_ins).
void wsmod_stand_in_draw(const WSModFarView* view, const WSModStandInDrawn* drawn, size_t count);

#endif
