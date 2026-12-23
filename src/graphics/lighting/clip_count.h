// clip_count - counting, on the GPU, how much of the scene's light is brighter than white (debug_log_clipped)
//
// About once a second the light target is counted by a compute pass (clip_cs) whose result is read back a few frames
// later without waiting; every 10 seconds clip_stats words what was counted for the log.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_CLIP_COUNT_H
#define WSMOD_LIGHTING_CLIP_COUNT_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call once the game's device exists, to make what counting needs.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
/// @return False if it could not be made (logged): nothing will be counted.
[[nodiscard]] bool wsmod_clip_count_init(ID3D11Device* device, ID3D11DeviceContext* immediate);

/// Call each frame when the scene's light is finished, on the thread that renders: counts it if a second has passed
/// since the last time, and logs when it is time. Does nothing if init failed or was not called.
///
/// @param light   A view of the light target.
/// @param width   Its width in pixels.
/// @param height  Its height in pixels.
void wsmod_clip_count_frame(ID3D11ShaderResourceView* light, UINT width, UINT height);

#endif
