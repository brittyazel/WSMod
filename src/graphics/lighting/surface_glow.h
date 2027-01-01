// surface_glow - how much of each surface's color is its own glow, kept for the bloom and the last color pass
//
// The game marks it: the first picture of the G-buffer has a surface's color, and in its alpha how much of that is glow,
// which its lighting adds without any light (ModelPS and LightSunSkyPS, build 16042). Lamps, signs, and screens have it,
// and white walls do not. The bloom's first step makes halos around such things by it, and in HDR the last color pass
// shows them brighter than white. As the game draws the plants'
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

/// What a pass has of it.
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

/// Call before the draw of a pass that reads the copy: binds it. Without one the pass reads nothing that glows.
///
/// @param context  The game's immediate context.
/// @return What there is.
WSModGlowUse wsmod_surface_glow_bind(ID3D11DeviceContext* context);

/// Call after that draw.
///
/// @param context  The game's immediate context.
void wsmod_surface_glow_unbind(ID3D11DeviceContext* context);

/// Call at the end of each frame, before it is shown: clears the surfaces for the next.
///
/// @param context        The game's immediate context.
/// @param screen_width   The frame's, in pixels: by it the world's surfaces are told from a portrait's.
/// @param screen_height  The same.
/// @param wanted         Take a copy in the next.
void wsmod_surface_glow_frame_end(ID3D11DeviceContext* context, UINT screen_width, UINT screen_height, bool wanted);

/// Call when the game makes another device: the copy is the old one's.
void wsmod_surface_glow_device_lost();

#endif
