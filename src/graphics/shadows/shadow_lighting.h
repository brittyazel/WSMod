// shadow_lighting - the shadowed lighting draws, given constants without the game's own shadow lookup
//
// The game's lighting looks its shadow up in its map unless its fade, in cb1, says it is out of reach. A draw that gets
// the filter's shadow (shadow_filter) must not look for itself, so it is given a copy of its cb1 with a fade that says
// so (unshadowed_cs, shadow_lighting.hlsl), and the game's back after. Every call is on the thread that renders, with
// the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_LIGHTING_H
#define WSMOD_SHADOW_LIGHTING_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// Call when the game makes its device.
///
/// @param device    The game's device.
/// @param context1  Its immediate context's ID3D11DeviceContext1, for constant buffers bound with an offset. May be
///                  nullptr.
void wsmod_shadow_lighting_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1);

/// At a lighting draw that reads the map: makes the copy of its cb1.
///
/// @param context  The immediate context, at the lighting draw.
/// @return False if the draw has no cb1, or our objects could not be made (logged once): it keeps the game's shadow.
[[nodiscard]] bool wsmod_shadow_lighting_make(ID3D11DeviceContext* context);

/// After that, once the draw has the filter's shadow: gives it the copy, keeping the game's for
/// wsmod_shadow_lighting_after_draw.
///
/// @param context  The immediate context, at the lighting draw.
void wsmod_shadow_lighting_bind(ID3D11DeviceContext* context);

/// After each of the game's draws: puts the game's cb1 back, if wsmod_shadow_lighting_bind changed it.
///
/// @param context  The immediate context.
void wsmod_shadow_lighting_after_draw(ID3D11DeviceContext* context);

#endif
