// shadow_map_pass - what the game's draws into the shadow map are given instead of its own: a viewport made to fill
// the map (with map_size) and zoomed onto the shadows' reach (the refit), a rasterizer state with the depth bias made
// as much smaller as the texels, and the whole map as the scissor rectangle
//
// It is set once for the whole shadow pass: Direct3D keeps state between draws, so each draw only checks whether the
// game has set its own since (swapping and putting back around every one of its ~580 draws cost a dozen calls each).
// When the pass ends, the game's own state goes back, unless it has set another since: its engine may skip setting what
// it thinks is still set. The immediate context's pass is kept here; each recording of the pass on another thread
// (parallel_draws) gets a WSModShadowMapPass of its own, started from it. The biased rasterizer states are made once
// and shared (raster_states).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_MAP_PASS_H
#define WSMOD_SHADOW_MAP_PASS_H

#include "shadow_zoom.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>


/// One recording's map pass.
typedef struct WSModShadowMapPass WSModShadowMapPass;

/// Call when the game makes its device.
///
/// @param device  The game's device, which makes the biased rasterizer states.
void wsmod_shadow_map_pass_device_made(ID3D11Device* device);

/// At each of the game's draws into the map on the immediate context: our viewport and rasterizer state (and scissor)
/// bound, unless they still are.
///
/// @param c         The immediate context.
/// @param map_size  The map's width and height, in texels; 0: unknown (the game's viewport is kept).
/// @param zoom      The zoom fixed for this pass; nullptr: not zoomed.
void wsmod_shadow_map_pass_draw(ID3D11DeviceContext* c, UINT map_size, const WSModShadowZoom* zoom);

/// When the shadow pass ends on the immediate context (the game binds other targets, or draws elsewhere): the game's
/// own state back, except what it has set anew since.
///
/// @param c  The immediate context.
void wsmod_shadow_map_pass_end(ID3D11DeviceContext* c);

/// When a recording of the game's draws begins on another thread, on the thread that renders: if they are into the
/// map, starts the recording's map pass from the immediate context's.
///
/// @param into_map  Whether the game's depth target now is the map.
/// @return The recording's pass, or nullptr when the draws are not into the map (or it could not be made: its draws
///         keep the game's state, as without the refit, for a frame).
[[nodiscard]] WSModShadowMapPass* wsmod_shadow_map_pass_recording_begin(bool into_map);

/// At each recorded draw into the map, on the recording's thread: as wsmod_shadow_map_pass_draw.
///
/// @param pass      The recording's pass.
/// @param c         The deferred context.
/// @param map_size  The map's width and height, in texels.
/// @param zoom      The zoom fixed for this pass; nullptr: not zoomed.
void wsmod_shadow_map_pass_recorded_draw(WSModShadowMapPass* pass, ID3D11DeviceContext* c, UINT map_size,
                                         const WSModShadowZoom* zoom);

/// When the recording ends: nothing to put back (its command list leaves the deferred context, and the immediate
/// context's state is kept when it is played back); its pass is freed.
///
/// @param pass  The recording's pass. May be nullptr.
void wsmod_shadow_map_pass_recording_end(WSModShadowMapPass* pass);

#endif
