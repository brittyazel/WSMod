// surface_glow - how much of each surface's color is its own glow, kept for the last color pass
//
// The game marks it: the first picture of the G-buffer has a surface's color, and in its alpha how much of that is glow,
// which its lighting adds without any light (ModelPS and LightSunSkyPS, build 16042). Lamps, signs, and screens have it,
// and white walls do not. In HDR the last color pass shows such things brighter than white. As the game draws the plants'
// surfaces into the same picture later, it is copied at a frame's first sunlight draw. See-through things have no such
// mark.
//
// The game never clears that picture: where no surface is drawn, as in the sky, it has what was there frames ago. So it
// is cleared here at the end of each frame.
//
// An empty file wsmod\glow_view has only what glows shown, without the world around it: for a look at what is marked.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_SURFACE_GLOW_H
#define WSMOD_LIGHTING_SURFACE_GLOW_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// What the last color pass has of it.
typedef enum {
    WSMOD_GLOW_NONE, ///< Nothing: no copy was taken.
    WSMOD_GLOW_RAISED, ///< It is bound.
    WSMOD_GLOW_ALONE, ///< It is, and only what glows is to be shown.
} WSModGlowUse;

/// Call when the game makes a pixel shader: notes the one that lights by the sun.
///
/// @param bytecode  The bytecode the game passed to CreatePixelShader.
/// @param size      Its size in bytes.
/// @param shader    The shader.
void wsmod_surface_glow_shader_made(const void* bytecode, SIZE_T size, ID3D11PixelShader* shader);

/// Call before each draw: takes the copy at the right one.
///
/// @param context  The game's immediate context.
void wsmod_surface_glow_drawn(ID3D11DeviceContext* context);

/// Call once a frame, at the last color pass: binds the copy for it.
///
/// @param context  The game's immediate context.
/// @param wanted   Take one in the next frame.
/// @return What there is.
[[nodiscard]] WSModGlowUse wsmod_surface_glow_bind(ID3D11DeviceContext* context, bool wanted);

/// Call after that draw.
///
/// @param context  The game's immediate context.
void wsmod_surface_glow_unbind(ID3D11DeviceContext* context);

/// Call at the end of each frame, before it is shown: clears the surfaces for the next.
///
/// @param context  The game's immediate context.
void wsmod_surface_glow_frame_end(ID3D11DeviceContext* context);

/// Call when the game makes another device: the copy is the old one's.
void wsmod_surface_glow_device_lost();

#endif
