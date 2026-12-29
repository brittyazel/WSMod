// shadow_cost - the GPU time of the shadows' work, logged with debug_log_cost
//
// Timestamps around the game's shadow pass (from the game binding the map to the first draw elsewhere), the filter's
// shadow and putting that in, and the whole frame (from its first draw to the next one's), read back a few frames
// later without waiting. Every 10 seconds: what each took per frame on average, and its longest. Every call is on the
// thread that renders, with the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_COST_H
#define WSMOD_SHADOW_COST_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// What is timed.
typedef enum {
    WSMOD_SHADOW_COST_MAP, ///< The game's shadow pass (begun and ended by map_bound and draw_seen).
    WSMOD_SHADOW_COST_FILTER, ///< The filter's shadow.
    WSMOD_SHADOW_COST_COPY, ///< The shadow put into the G-buffer's copy.
    WSMOD_SHADOW_COST_FRAME, ///< The frame, from its first draw to the next one's (frame_end and draw_seen).
    WSMOD_SHADOW_COST_KINDS,
} WSModShadowCostKind;

/// Call from the feature's apply, with debug_log_cost on: the timing starts once the device is made.
void wsmod_shadow_cost_enable();

/// Call when the game makes its device: makes the GPU timer, if enabled. If it cannot be made, timing stays off.
///
/// @param device  The game's device.
void wsmod_shadow_cost_device_made(ID3D11Device* device);

/// Starts timing `kind`.
///
/// @param context  The immediate context.
/// @param kind     What is timed.
/// @return The slot to pass to wsmod_shadow_cost_end, or WSMOD_GPU_TIMER_NONE (off, or the GPU is that far behind).
[[nodiscard]] int wsmod_shadow_cost_begin(ID3D11DeviceContext* context, WSModShadowCostKind kind);

/// Ends a timing.
///
/// @param context  The immediate context.
/// @param slot     What wsmod_shadow_cost_begin returned; WSMOD_GPU_TIMER_NONE does nothing.
void wsmod_shadow_cost_end(ID3D11DeviceContext* context, int slot);

/// Call when the game binds the map to render it: the first time since a lighting draw read it (wsmod_shadow_cost_lit),
/// a new shadow pass, whose timing starts.
///
/// @param context  The immediate context.
void wsmod_shadow_cost_map_bound(ID3D11DeviceContext* context);

/// Call at each lighting draw that reads the map: the next binding of the map begins a new shadow pass.
void wsmod_shadow_cost_lit();

/// Call at the end of each frame (before Present): the next draw begins a new frame's timing.
void wsmod_shadow_cost_frame_end();

/// Call before each of the game's draws (and after recorded ones are played back): at a frame's first, the last frame's
/// timing ends, the timings the GPU has finished are taken (and logged every 10 seconds), and the frame's own begins;
/// the shadow pass's ends at the first draw that is not into the map.
///
/// @param context   The immediate context.
/// @param into_map  Whether the game's depth target now is the map.
void wsmod_shadow_cost_draw_seen(ID3D11DeviceContext* context, bool into_map);

#endif
