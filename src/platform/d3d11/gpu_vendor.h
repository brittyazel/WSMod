// gpu_vendor - who makes the game's graphics card, and the driver setting WSMod's graphics features need on NVIDIA's
//
// With NVIDIA's "Threaded optimization" on (the driver runs its work on a thread of its own), ssao and shadows drew a
// faint, warped copy of the scene on Windows; DXVK and AMD's driver did not. WSMod cannot change the driver's settings
// without changing the user's system, so it says once in wsmod.log what to set, and the README's troubleshooting says
// the same.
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

/// Call when a feature that "Threaded optimization" can upset starts on the game's device: the first time, on an NVIDIA
/// card on Windows itself, logs what to do if the scene shows a ghost.
///
/// @param device   The game's device.
/// @param feature  The feature's name, for the log.
void wsmod_gpu_note_threaded_optimization(ID3D11Device* device, const char* feature);

#endif
