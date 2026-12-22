// shadow_map_pass - what the game's draws into the shadow map are given instead of its own: a viewport made to fill
// the map (with map_size) and zoomed onto the shadows' reach (the refit), a rasterizer state with the depth bias made
// as much smaller as the texels, and the whole map as the scissor rectangle
//
// It is set once for the whole shadow pass: Direct3D keeps state between draws, so each draw only checks whether the
// game has set its own since (swapping and putting back around every one of its ~580 draws cost a dozen calls each).
// When the pass ends, the game's own state goes back, exactly as it had it: its engine may skip setting what it thinks
// is still set. The immediate context's pass is kept here; each recording of the pass on another thread
// (parallel_draws) gets a WSModShadowMapPass of its own, started from it. The biased rasterizer states are made once
// and shared (raster_states). With debug_log_recorded it logs every 10 seconds how many recordings were given ours, and
// one recorded and one immediate draw in detail.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_MAP_PASS_H
#define WSMOD_SHADOW_MAP_PASS_H

#include "shadow_zoom.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stddef.h>

/// The size of the text wsmod_shadow_map_pass_take_biases writes, terminator included.
#define WSMOD_SHADOW_MAP_PASS_BIASES_SIZE (6 * 24 + 8)

/// One recording's map pass.
typedef struct WSModShadowMapPass WSModShadowMapPass;

/// Call when the game makes its device.
///
/// @param device  The game's device, which makes the biased rasterizer states.
void wsmod_shadow_map_pass_device_made(ID3D11Device* device);

/// Call from the feature's apply, with debug_log_recorded on.
void wsmod_shadow_map_pass_log_recorded();

/// At each of the game's draws into the map on the immediate context: our viewport and rasterizer state (and scissor)
/// bound, unless they still are.
///
/// @param c         The immediate context.
/// @param map_size  The map's width and height, in texels; 0: unknown (the game's viewport is kept).
/// @param zoom      The zoom fixed for this pass; nullptr: not zoomed.
void wsmod_shadow_map_pass_draw(ID3D11DeviceContext* c, UINT map_size, const WSModShadowZoom* zoom);

/// When the shadow pass ends on the immediate context (the game binds other targets, or draws elsewhere): the game's
/// own state back, exactly as it had it.
///
/// @param c  The immediate context.
void wsmod_shadow_map_pass_end(ID3D11DeviceContext* c);

/// The game's own rasterizer state and first viewport for the draw into the map now on the immediate context, ours
/// being bound in their place (a WSModShadowLogGameMapState, for debug_log_shadow).
///
/// @param c            The immediate context, before a draw into the map.
/// @param raster       Receives the game's rasterizer state's description, when it has one.
/// @param have_raster  Receives whether it has one.
/// @param viewport     Receives the game's first viewport.
void wsmod_shadow_map_pass_game_state(ID3D11DeviceContext* c, D3D11_RASTERIZER_DESC* raster, bool* have_raster,
                                      D3D11_VIEWPORT* viewport);

/// When a recording of the game's draws begins on another thread, on the thread that renders: with debug_log_recorded,
/// the counts logged every 10 seconds; when the draws go into the map, the immediate context's pass so far, for the
/// recording (the deferred context starts with what is bound).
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

/// With debug_log_shadow: the pairs of the game's depth bias and ours seen on the immediate context since the last
/// call, as " 1000 to 250, 2000 to 500" (" none seen" without one), for the refit's log. The pairs start again.
///
/// @param out   Receives the text.
/// @param size  Its size, in bytes: WSMOD_SHADOW_MAP_PASS_BIASES_SIZE holds every pair.
void wsmod_shadow_map_pass_take_biases(char* out, size_t size);

#endif
