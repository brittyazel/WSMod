// assao - works the occlusion out, with Intel's ASSAO at its high quality (see assao.hlsl)
//
// It draws the finished occlusion, at the screen's size, into the texture it is given. Nothing is kept from frame to
// frame: what was, stayed behind as plants swayed.
//
// Every call is on the thread that renders, with the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ASSAO_H
#define WSMOD_ASSAO_H

#include "../../platform/d3d11/fullscreen.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// How far around each point it looks. Not a setting (tried in game).
constexpr float WSMOD_ASSAO_RADIUS_M = 0.6f;
/// How far from the camera the occlusion is gone; it fades from half of that.
constexpr float WSMOD_ASSAO_FADE_TO_M = 300.0f;

/// Call before the first wsmod_assao_run, and again when the screen's size changes: makes what it needs for that size.
///
/// @param device    The game's device.
/// @param width     The screen's width in pixels.
/// @param height    Its height.
/// @param strength  How much it darkens: 1, as chosen for the game.
/// @return False if something could not be made: it must not be run.
[[nodiscard]] bool wsmod_assao_make(ID3D11Device* device, UINT width, UINT height, float strength);

/// What one run works from, besides the game's camera constants, which its lighting draw has bound as b0.
typedef struct {
    ID3D11ShaderResourceView* depth; ///< The scene's depth.
    ID3D11ShaderResourceView* normals; ///< The G-buffer's normals.
    bool plants; ///< Only grass and shrubs show, what the run before, without this, did not have: the rest is not
                 ///< worked out, and they are darkened less.
    ID3D11RenderTargetView* out; ///< Receives the occlusion, at the screen's size.
} WSModAssaoRun;

/// Call, once made, inside a saved pass state with a blend state bound that writes every channel, at a lighting draw
/// that reads the hardware depth: the camera is read from the game's b0. It leaves its own constants (b1),
/// samplers (s0-s2), viewport, and target bound, and no textures.
///
/// @param c           The game's immediate context.
/// @param fullscreen  What full-screen passes draw with.
/// @param run         What to work from.
void wsmod_assao_run(ID3D11DeviceContext* c, const WSModD3D11Fullscreen* fullscreen, const WSModAssaoRun* run);

#endif
