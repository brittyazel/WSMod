// game_passes - the passes of the game that read or paint the light, drawn with shaders of ours (lighting.hlsl)
//
// Five of the game's pixel shaders: the last color pass (WorldPS, with and without a color-grading table), the
// bloom's first step (Downsample1_2PS#1), which read the finished light, and the sky's two (SkyPS). Which one a draw
// is made with is noted on the shader when the game makes it, by its bytecode's checksum.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_GAME_PASSES_H
#define WSMOD_LIGHTING_GAME_PASSES_H

#include "options.h"
#include "surface_glow.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// One of them.
typedef enum {
    WSMOD_PASS_WORLD, ///< WorldPS#0, the last color pass without a color-grading table.
    WSMOD_PASS_WORLD_GRADED, ///< WorldPS#1, with one.
    WSMOD_PASS_BLOOM, ///< Downsample1_2PS#1, the bloom's first step.
    WSMOD_PASS_SKY, ///< SkyPS#0, the sky behind its clouds.
    WSMOD_PASS_SKY_HAZE, ///< SkyPS#1, the picture of it the haze takes its color from.
    WSMOD_PASSES, ///< How many; as an answer: none of them.
} WSModGamePass;

/// Call when the game makes a pixel shader: notes on it which of these it is, if it is one.
///
/// @param bytecode  The bytecode the game passed to CreatePixelShader.
/// @param size      Its size in bytes.
/// @param shader    The shader.
void wsmod_game_passes_shader_made(const void* bytecode, SIZE_T size, ID3D11PixelShader* shader);

/// Call when the game makes its device: makes our shaders and their constants. What cannot be made is logged, and the
/// game's is drawn.
///
/// @param device   The game's device.
/// @param options  The settings.
void wsmod_game_passes_device_made(ID3D11Device* device, const WSModLightingOptions* options);

/// Call once a frame, at the last color pass: has the shaders go by these from there on.
///
/// @param context  The game's immediate context.
/// @param options  The settings.
/// @param day      How much of a day it is, 0 to 1.
/// @param brightest  The brightest light the monitor is given, white being 1; 1: the picture ends there.
/// @param glow     What is bound of the surfaces' glow.
void wsmod_game_passes_set(ID3D11DeviceContext* context, const WSModLightingOptions* options, float day,
                           float brightest, WSModGlowUse glow);

/// Call before a draw to learn which of the passes it is.
///
/// @param context  The game's immediate context.
/// @return It; WSMOD_PASSES for another, and for one that reads a light that is not 16-bit float (a portrait's).
[[nodiscard]] WSModGamePass wsmod_game_passes_drawn(ID3D11DeviceContext* context);

/// Call to draw it with our shader: binds its constants.
///
/// @param context   The game's immediate context.
/// @param pass      Which it is, not WSMOD_PASSES.
/// @param original  Have it give the game's own picture: light, bloom, and colors cut off at white.
/// @return Our shader, or nullptr for the game's: ours could not be made.
[[nodiscard]] ID3D11PixelShader* wsmod_game_passes_shader(ID3D11DeviceContext* context, WSModGamePass pass,
                                                          bool original);

#endif
