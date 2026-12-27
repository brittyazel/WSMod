// beam_passes - works the godrays out from the sun's shadow map, and adds them to the picture
//
// They are worked out at the first lighting draw of a frame that reads the shadow map, where all they need is bound:
// the scene's depth (t3), the map and its sampler (t9, s9), the camera and the sun (cb0, cb1). They are added to the
// lit picture only once it is finished, before its bloom: grass and see-through things are drawn after the lighting,
// and would cover them. Every call is on the thread that renders, with the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_BEAM_PASSES_H
#define WSMOD_BEAM_PASSES_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// How beams look, laid out as godrays.hlsl's cbuffer Beams.
typedef struct {
    float strength;
    float reach_m;
    float haze;
    float only; ///< 1: the beams replace the picture.
    float noise; ///< Set by the passes.
    float feet_m; ///< Set by the passes: wsmod_beam_passes_work_out's.
    float none_below_m;
    float full_above_m;
    float light_kept; ///< How much of the game's light the sun or moon has kept, 0 to 1.
    float unused[3];
} WSModBeamLook;

/// Call when the game makes its device.
///
/// @param device    The game's device.
/// @param context1  Its immediate context's ID3D11DeviceContext1. May be nullptr.
/// @param log_cost  Time the passes and log it.
void wsmod_beam_passes_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1, bool log_cost);

/// Call to change how beams look from the next frame on.
///
/// @param look  How.
void wsmod_beam_passes_set_look(const WSModBeamLook* look);

/// Call before a lighting draw that reads the shadow map: works the frame's beams out, if they are not yet and the
/// draw lights the whole picture by the hardware depth (not the water, nor a character's portrait).
///
/// @param c       The immediate context, at the draw.
/// @param feet_m  How high the player stands from the camera, in metres (mostly below 0).
void wsmod_beam_passes_work_out(ID3D11DeviceContext* c, float feet_m);

/// Call before a draw that reads the finished light: adds the frame's beams to it, once.
///
/// @param c      The immediate context, at the draw.
/// @param light  The draw's view of the light. May be nullptr.
void wsmod_beam_passes_add(ID3D11DeviceContext* c, ID3D11ShaderResourceView* light);

/// Call at the end of each frame: the beams are worked out anew in the next.
///
/// @param c  The immediate context.
void wsmod_beam_passes_frame_end(ID3D11DeviceContext* c);

#endif
