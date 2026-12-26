// far_land - the land behind the view distance, drawn of the ground it is made of
//
// The game draws it with LandLowPS (build 16042): the land's shape filled with the sky's colours, from the view
// distance on. When it starts to, this draws the land as patches of its own (land_patches), of the ground the game has
// there close by (land_ground), lit like everything outdoors by the sun or moon and the sky. It goes into a picture of
// its own, from three quarters of the view distance on. Once the detailed world is lit that picture is laid behind it,
// and the world's ground is blended into it, a little at three quarters of the view distance and all of it at the end:
// so nothing changes all at once as the player walks. What stands on the ground is not: the game fades that out itself.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_FAR_LAND_H
#define WSMOD_DISTANCE_RENDER_FAR_LAND_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stddef.h>
#include <stdint.h>

/// Call to know whether some bytecode is one of LandLowPS's variants.
///
/// @param bytecode  The bytecode the game passed to CreatePixelShader. May be nullptr.
/// @param size      Its size in bytes.
/// @return True if so.
[[nodiscard]] bool wsmod_is_far_land_shader(const void* bytecode, size_t size);

/// Call once, when the game has made its device: makes the shaders and what they need.
///
/// @param device     The device.
/// @param immediate  Its immediate context.
/// @return False if something cannot be made (logged): the far land stays the game's.
[[nodiscard]] bool wsmod_far_land_init(ID3D11Device* device, ID3D11DeviceContext* immediate);

/// Call before each of the game's draws of the far land, on the thread that renders. At the first of a frame the land
/// is drawn.
///
/// @param context  The game's immediate context.
/// @return The shader to draw with, which leaves out what was drawn, or nullptr for the game's.
[[nodiscard]] ID3D11PixelShader* wsmod_far_land_draw(ID3D11DeviceContext* context);

/// Call once all the haze was laid over the lit world, before anything else is drawn, on the thread that renders:
/// blends the world into the land, once a frame. Haze laid after it would lie twice over the ground, but not over the
/// land behind that, and the ground would end in a line.
void wsmod_far_land_blend();

/// Call at the end of each frame, on the thread that renders. If no land was drawn in it, as while a world is loading,
/// the land around the player is read already.
///
/// @param on  The player's character is in the world, and the feature is not switched off.
/// @return True if the land was drawn, and that around the player is there.
[[nodiscard]] bool wsmod_far_land_frame_end(bool on);

#endif
