// shadow_cost - the GPU time of the shadows' work, logged with debug_log_cost
//
// Timestamps around the game's shadow pass (from the game binding the map to the first draw elsewhere), the filter's
// shadow and its G-buffer copy, and the whole frame (from its first draw to the next one's), read back a few frames
// later without waiting. Every 10 seconds: what each took per frame on average, and its longest. With the character
// map, the map is also turned off every other 10-second window, to compare the frame with it and without it, and the
// CPU time it takes is logged. Every call is on the thread that renders, with the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_COST_H
#define WSMOD_SHADOW_COST_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

/// What is timed.
typedef enum {
    WSMOD_SHADOW_COST_MAP, ///< The game's shadow pass (begun and ended by map_bound and draw_seen).
    WSMOD_SHADOW_COST_FILTER, ///< The filter's shadow.
    WSMOD_SHADOW_COST_COPY, ///< The filter's G-buffer copy.
    WSMOD_SHADOW_COST_FRAME, ///< The frame, from its first draw to the next one's (frame_end and draw_seen).
    WSMOD_SHADOW_COST_KINDS,
} WSModShadowCostKind;

/// Call from the feature's apply, with debug_log_cost on: the timing starts once the device is made.
///
/// @param characters  Whether the character map is on: it is then turned off every other window, and its CPU time
///                    logged.
void wsmod_shadow_cost_enable(bool characters);

/// Call when the game makes its device: makes the GPU timer, if enabled. If it cannot be made, timing stays off.
///
/// @param device  The game's device.
void wsmod_shadow_cost_device_made(ID3D11Device* device);

/// Whether the GPU time is being logged: enabled, and the timer made.
///
/// @return True if on.
[[nodiscard]] bool wsmod_shadow_cost_on();

/// Starts timing `kind`.
///
/// @param c     The immediate context.
/// @param kind  What is timed.
/// @return The slot to pass to wsmod_shadow_cost_end, or WSMOD_GPU_TIMER_NONE (off, or the GPU is that far behind).
[[nodiscard]] int wsmod_shadow_cost_begin(ID3D11DeviceContext* c, WSModShadowCostKind kind);

/// Ends a timing.
///
/// @param c     The immediate context.
/// @param slot  What wsmod_shadow_cost_begin returned; WSMOD_GPU_TIMER_NONE does nothing.
void wsmod_shadow_cost_end(ID3D11DeviceContext* c, int slot);

/// Call when the game binds the map to render it: the first time since a lighting draw read it (wsmod_shadow_cost_lit),
/// a new shadow pass, whose timing starts.
///
/// @param c  The immediate context.
void wsmod_shadow_cost_map_bound(ID3D11DeviceContext* c);

/// Call at each lighting draw that reads the map: the next binding of the map begins a new shadow pass.
void wsmod_shadow_cost_lit();

/// Call at the end of each frame (before Present): the next draw begins a new frame's timing.
void wsmod_shadow_cost_frame_end();

/// Call before each of the game's draws (and after recorded ones are played back): at a frame's first, the last frame's
/// timing ends, the timings the GPU has finished are taken (and logged every 10 seconds) and the frame's own begins;
/// the shadow pass's ends at the first draw that is not into the map.
///
/// @param c         The immediate context.
/// @param into_map  Whether the game's depth target now is the map.
void wsmod_shadow_cost_draw_seen(ID3D11DeviceContext* c, bool into_map);

/// Whether the character map is off for this window, to compare (never without debug_log_cost).
///
/// @return True if the character map should not be drawn now.
[[nodiscard]] bool wsmod_shadow_cost_characters_paused();

/// Adds CPU time the character map took (telling characters' draws apart, and drawing them again).
///
/// @param ticks  Performance-counter ticks (wsmod_clock_ticks).
/// @param draws  Characters' draws drawn again.
void wsmod_shadow_cost_add_characters(int64_t ticks, unsigned draws);

#endif
