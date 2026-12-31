// rain_drawing - draws the rain into a frame's finished light, before the game reads it
//
// Everything of the world is in that light by then, see-through things too. What hides the drops is the depth of the
// solid world, which the game's lighting reads: it is kept from there to the end of the frame's world.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_RAIN_DRAWING_H
#define WSMOD_WEATHER_RAIN_DRAWING_H

#include "rain_fall.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// Call when the game makes its device.
///
/// @param device    The device.
/// @param context1  Its immediate context's ID3D11DeviceContext1; nullptr: there is no rain.
/// @param log_cost  Time the drawing and log it.
void wsmod_rain_drawing_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1, bool log_cost);

/// Call before a draw of the game's lighting: keeps the depth it reads, if it lights the whole picture by that.
///
/// @param context  The immediate context, at the draw.
void wsmod_rain_drawing_keep_depth(ID3D11DeviceContext* context);

/// Call before a draw that reads the finished light, to know whether rain can be drawn into it now, and how large it
/// is.
///
/// @param light  The draw's view of the light. May be nullptr.
/// @return Its height in pixels; 0 if there is no depth for it, as after the first such draw.
[[nodiscard]] UINT wsmod_rain_drawing_ready(ID3D11ShaderResourceView* light);

/// Call before the first draw with a map of roofs, and whenever there is another.
///
/// @param context  The immediate context.
/// @param roofs    The map.
/// @return False if it cannot be handed to the graphics card (logged): draw without.
[[nodiscard]] bool wsmod_rain_drawing_take_roofs(ID3D11DeviceContext* context, const WSModRoofMap* roofs);

/// Call then to draw the rain, once a frame.
///
/// @param context  The immediate context, at the draw.
/// @param light    The draw's view of the light.
/// @param rows     The shader's numbers.
/// @param amount   How much to draw.
void wsmod_rain_drawing_draw(ID3D11DeviceContext* context, ID3D11ShaderResourceView* light, const WSModRainRows* rows,
                             WSModRainAmount amount);

/// Call at the end of each frame, and when the device is lost: lets go of the depth.
///
/// @param context  The immediate context; nullptr when the device is lost.
void wsmod_rain_drawing_frame_end(ID3D11DeviceContext* context);

#endif
