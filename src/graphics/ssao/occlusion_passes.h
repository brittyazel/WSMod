// occlusion_passes - the passes that work the occlusion out and put it into the picture
//
// Three passes (ssao.hlsl) work it out from the scene's depth: the distances copied at half the size, both looks (the
// wide one and the detail) into the two channels of one texture, and their average over 4x4 pixels. A last pass puts
// the finished occlusion somewhere: into the G-buffer's alpha, over the light a round added to its lit image, or over
// the whole lit image to look at it. The game's pipeline state is saved before and put back after. This module owns the
// shaders, states and textures of all that; when to do it, and whether the finished occlusion still holds, is ssao.c's.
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

/// One look: how far around each point it looks, how much it darkens, and how far from the camera it reaches.
typedef struct {
    float radius_m;
    float strength; ///< 0: the look is off.
    float fade_m; ///< Where it is gone; it fades from half of that.
} WSModOcclusionLook;

/// What the passes are made with.
typedef struct {
    WSModOcclusionLook wide;
    WSModOcclusionLook detail;
    float direct; ///< 0..1: how much of the occlusion the sun's and the lamps' light gets.
} WSModOcclusionSettings;

/// Where the last pass puts the finished occlusion.
typedef enum {
    WSMOD_OCCLUSION_INTO_ALPHA, ///< Multiplied into the target's alpha.
    WSMOD_OCCLUSION_OVER_ADDED_LIGHT, ///< Over the light the target has more than `before`.
    WSMOD_OCCLUSION_SHOWN, ///< Drawn in the target's place (debug_show_ao).
} WSModOcclusionUse;

/// One run of the passes.
typedef struct {
    ID3D11Buffer* camera; ///< The game's camera constants.
    ID3D11ShaderResourceView* depth; ///< The scene's depth, to work the occlusion out from; nullptr: what was worked
                                     ///< out last is used.
    ID3D11ShaderResourceView* normals; ///< With `depth`: the G-buffer's normals.
    WSModOcclusionUse use;
    ID3D11RenderTargetView* out; ///< The last pass's target.
    ID3D11ShaderResourceView* before; ///< With WSMOD_OCCLUSION_OVER_ADDED_LIGHT: the target from before the light.
    bool sky_only; ///< The sun's and lamps' light gets none of it, so the alpha gets all of it.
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

/// Call, once ready, to run them.
///
/// @param c    The game's immediate context.
/// @param run  What to do.
void wsmod_occlusion_passes_run(ID3D11DeviceContext* c, const WSModOcclusionRun* run);

/// Whether they are running: the targets being set are not the game's.
///
/// @return True during wsmod_occlusion_passes_run.
[[nodiscard]] bool wsmod_occlusion_passes_running();

#endif
