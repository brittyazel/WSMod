// gpu_vendor - whether the game runs on NVIDIA's own Windows driver, and the note about the ghost seen there
//
// With NVIDIA's Windows driver, ssao and shadows can draw a faint, warped copy of an earlier view (a ghost), with the
// driver's "Threaded optimization" on or off; DXVK and AMD's driver have not. Until that is solved, wsmod.log says once
// what a player can do, and the README's troubleshooting says the same.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_GPU_VENDOR_H
#define WSMOD_D3D11_GPU_VENDOR_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call to know whether the device runs on an NVIDIA graphics card with NVIDIA's own Windows driver (not under Wine,
/// where DXVK stands in for D3D11).
///
/// @param device  The game's device.
/// @return True for an NVIDIA adapter, on Windows itself.
[[nodiscard]] bool wsmod_gpu_native_nvidia(ID3D11Device* device);

/// Call when a feature that can draw the ghost starts on the game's device: the first time, on an NVIDIA
/// card on Windows itself, logs what to do if the scene shows a ghost.
///
/// @param device   The game's device.
/// @param feature  The feature's name, for the log.
void wsmod_gpu_note_ghost(ID3D11Device* device, const char* feature);

#endif
