// shadow_characters - the characters near the player drawn again into a shadow map of their own (with
// shadow_darkness_percent above 0)
//
// The game's shadow map keeps only what is nearest the sun: under a tree's canopy, a character standing in the
// canopy's shadow is not in it at all, and its shadow there could take no sky light. So the draws into the map of the
// characters near the player are drawn a second time into a map of our own (the character map), which only they are
// in, through the same view (the viewport moved so that a window of the map's texels around the player falls on it,
// texel for texel): the filter reads it for the shadow that takes sky light. A character's draw is one whose vertex
// shader takes a character's input (shader_scan) and that binds a bone palette.
//
// Only the characters near the player are drawn into it: each redraw binds our map and the game's again, which in DXVK
// ends and begins a render pass, and redrawing all ~475 characters' draws a frame made the shadow pass half again as
// long. Every 500 ms, the constants that place each character's draw are copied as it is made (the game refills its
// constant buffers during the pass, so they cannot be read later), and once they reach the CPU, the draws whose shadow
// passes within 11 m of the player (near_characters) are remembered by what they draw: their buffers and the call's
// counts. Each frame, a character's draw that matches one is drawn into the character map. The filter fades its shadow
// out between 5 and 8 m from the player, so none is seen to come or go: a hard limit had a big character's shadow
// switch between darker and lighter as it moved. The others' shadows take sky light by their height only.
//
// Draws recorded on other threads (parallel_draws) get a WSModShadowCharactersRecording each, begun and ended on the
// thread that renders; wsmod_shadow_characters_recorded_draw and _after_recorded_draw run on the recording's thread.
// wsmod_shadow_characters_vertex_shader_made is called on whichever thread makes the shader. Every other call is on
// the thread that renders, with the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_CHARACTERS_H
#define WSMOD_SHADOW_CHARACTERS_H

#include "shadow_filter.h"
#include "shadow_zoom.h"

#include "../../platform/d3d11/constants.h"
#include "../../platform/d3d11/hooks.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// Where the shadow map is, as the refit knows it, when the game binds the map to render it.
typedef struct {
    const float (*rows)[4]; ///< The lighting's cb1 rows 11-14 read back; nullptr until some are.
    float camera_m; ///< How far the camera is from what it looks at (for the log); 0: unknown.
    const WSModShadowZoom* zoom; ///< The zoom fixed for this pass; nullptr: not zoomed.
    UINT map_size; ///< The map's width and height, in texels.
} WSModShadowCharactersPlace;

/// The character map's part of one recording of the game's draws into the map on another thread.
typedef struct WSModShadowCharactersRecording WSModShadowCharactersRecording;

/// Call from the feature's apply, with shadow_darkness_percent above 0.
void wsmod_shadow_characters_enable();

/// Whether the character map is on (enabled; it may still fail to be made).
///
/// @return True if on.
[[nodiscard]] bool wsmod_shadow_characters_on();

/// Call when the game makes its device.
///
/// @param device     The game's device.
/// @param context1   Its immediate context's ID3D11DeviceContext1; nullptr: no draw is a character's (how much of
///                   the bone palette is bound cannot be told).
/// @param constants  Reads the game's constants (d3d11/constants). May be nullptr: copied directly.
void wsmod_shadow_characters_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                         WSModD3D11Constants* constants);

/// When the game makes a vertex shader (on any thread): marks the ones that take a character's input, while the
/// character map or debug_log_shadow is on.
///
/// @param shader    The shader made.
/// @param bytecode  Its DXBC bytecode.
/// @param size      Its size in bytes.
void wsmod_shadow_characters_vertex_shader_made(ID3D11VertexShader* shader, const void* bytecode, SIZE_T size);

/// When the game binds the map to render it: the first time since the lighting read it, a new pass (the places of an
/// earlier one taken in, this one's copied if it is time, and the window placed); the character map made and cleared.
///
/// @param c      The immediate context.
/// @param place  Where the map is.
void wsmod_shadow_characters_map_bound(ID3D11DeviceContext* c, const WSModShadowCharactersPlace* place);

/// Before each of the game's draws into the map on the immediate context: whether it is a character's near the player,
/// to be drawn into the character map after it (wsmod_shadow_characters_after_draw).
///
/// @param c  The immediate context.
void wsmod_shadow_characters_map_draw(ID3D11DeviceContext* c);

/// After each of the game's draws on the immediate context: a character's draw near the player drawn again into the
/// character map.
///
/// @param c         The immediate context.
/// @param map_size  The map's width and height, in texels; 0: nothing is drawn.
void wsmod_shadow_characters_after_draw(ID3D11DeviceContext* c, UINT map_size);

/// At each lighting draw that reads the map: the pass is over (its copies, if any, are on their way), and the
/// character map is cleared when the map is next bound.
///
/// @param c  The immediate context.
void wsmod_shadow_characters_lit(ID3D11DeviceContext* c);

/// The character map and its window, for the filter.
///
/// @param map_size  The map's width and height, in texels.
/// @return Its view (nullptr if it is off or not made) and window.
[[nodiscard]] WSModShadowFilterCharacters wsmod_shadow_characters_for_filter(UINT map_size);

/// Whether the draw into the map now on the immediate context is a character's (for debug_log_shadow's census).
///
/// @param c  The immediate context.
/// @return True if it is.
[[nodiscard]] bool wsmod_shadow_characters_is_draw(ID3D11DeviceContext* c);

/// Whether this pass's characters' places are being copied: its draws must be made on the immediate context, in
/// order.
///
/// @return True while they are.
[[nodiscard]] bool wsmod_shadow_characters_capturing();

/// When a recording of draws into the map begins on another thread: its part, if the character map is made and
/// cleared for this pass (the immediate context does both).
///
/// @param deferred  The deferred context the recording is on (its ID3D11DeviceContext1 is kept).
/// @param map_size  The map's width and height, in texels.
/// @return The recording's part, or nullptr: none of its draws is drawn into the character map.
[[nodiscard]] WSModShadowCharactersRecording* wsmod_shadow_characters_recording_begin(ID3D11DeviceContext* deferred,
                                                                                    UINT map_size);

/// Before a recorded draw into the map: whether it is a character's near the player, to be drawn into the character
/// map after it. Which of the pass's draws with the same buffers and counts it is cannot be told there (the pass is
/// shared among threads): any of them counts.
///
/// @param recording  The recording's part. May be nullptr: nothing is done.
/// @param c          The deferred context.
/// @param draw       The draw's call and arguments.
void wsmod_shadow_characters_recorded_draw(WSModShadowCharactersRecording* recording, ID3D11DeviceContext* c,
                                           const WSModD3D11Draw* draw);

/// After a recorded draw into the map: a character's near the player drawn again into the character map.
///
/// @param recording  The recording's part. May be nullptr: nothing is done.
/// @param c          The deferred context.
/// @param draw       The draw's call and arguments.
void wsmod_shadow_characters_after_recorded_draw(WSModShadowCharactersRecording* recording, ID3D11DeviceContext* c,
                                                 const WSModD3D11Draw* draw);

/// When the recording ends: its counts added to the pass's and the log's, and its part freed.
///
/// @param recording  The recording's part. May be nullptr.
void wsmod_shadow_characters_recording_end(WSModShadowCharactersRecording* recording);

#endif
