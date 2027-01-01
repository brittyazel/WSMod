// occlusion_passes - the passes that work the occlusion out and put it into the picture
//
// ASSAO (assao.h) works it out from the scene's depth and normals, at the screen's size. A last pass (ssao.hlsl) puts
// the finished occlusion somewhere: into the G-buffer's alpha, over the light a round added to its lit image, or over
// the whole lit image to look at it. The game's pipeline state is saved before and put back after. This module owns the
// finished occlusion and the last pass; when to do it, and whether that still holds, is ssao.c's.
//
// Every call is on the thread that renders, with the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_PASSES_H
#define WSMOD_OCCLUSION_PASSES_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// What the passes are made with.
typedef struct {
    float strength; ///< How much it darkens: 1, as chosen for the game.
    float direct; ///< 0..1: how much of the occlusion the sun's and the lamps' light gets.
} WSModOcclusionSettings;

/// Where the last pass puts the finished occlusion.
typedef enum {
    WSMOD_OCCLUSION_INTO_ALPHA, ///< Multiplied into the target's alpha, or with `plants` put in its place.
    WSMOD_OCCLUSION_OVER_ADDED_LIGHT, ///< Over the light the target has more than `before`.
    WSMOD_OCCLUSION_SHOWN, ///< Drawn in the target's place (debug_show_ao).
} WSModOcclusionUse;

/// One run of the passes.
typedef struct {
    /// The scene's depth, to work the occlusion out from; nullptr: what was worked out last is used. With it, only at a
    /// lighting draw that reads the hardware depth: the camera is in the b0 it has bound.
    ID3D11ShaderResourceView* depth;
    ID3D11ShaderResourceView* normals; ///< With `depth`: the G-buffer's normals.
    WSModOcclusionUse use;
    ID3D11RenderTargetView* out; ///< The last pass's target.
    ID3D11ShaderResourceView* before; ///< With WSMOD_OCCLUSION_OVER_ADDED_LIGHT: the target from before the light.
    /// With WSMOD_OCCLUSION_OVER_ADDED_LIGHT: the G-buffer's colors, whose alpha is how much of each is its own glow: that
    /// is not darkened.
    ID3D11ShaderResourceView* surfaces;
    /// Only the grass and shrubs of this round show: they are darkened less, and the alpha, which holds how far each
    /// has faded out, is not to darken them.
    bool plants;
} WSModOcclusionRun;

/// Call once the game has its device; nothing is made yet.
///
/// @param device    The device.
/// @param context1  Its immediate context's ID3D11DeviceContext1, for constant buffers bound with an offset. May be
///                  nullptr.
/// @param settings  What the passes are made with; copied.
void wsmod_occlusion_passes_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                        const WSModOcclusionSettings* settings);

/// Call before running the passes: makes what they need for a screen of this size, the shaders and states the first
/// time, the textures again when the size changes.
///
/// @param width   The screen's width in pixels.
/// @param height  Its height.
/// @param remade  Set to true if the textures are new, so that nothing worked out before is in them; else left alone.
/// @return False if something could not be made, now or before (logged then): the passes must not be run any more.
[[nodiscard]] bool wsmod_occlusion_passes_ready(UINT width, UINT height, bool* remade);

/// Whether something could not be made: the feature does nothing from then on.
///
/// @return True if so.
[[nodiscard]] bool wsmod_occlusion_passes_broken();

/// Call, once ready, at a draw that lights by the sun and the sky, before the pass over the light it adds: keeps what it
/// multiplies the surfaces' colors by.
///
/// @param context  The game's immediate context.
void wsmod_occlusion_passes_light(ID3D11DeviceContext* context);

/// Call, once ready, to run them.
///
/// @param context  The game's immediate context.
/// @param run      What to do.
void wsmod_occlusion_passes_run(ID3D11DeviceContext* context, const WSModOcclusionRun* run);

#endif
