// video_memory - how much memory the graphics card has of its own
//
// For a feature that keeps so much there that a small card would have to do without something of the game's: Direct3D
// makes everything asked for all the same, and moves it in and out of the computer's memory, which stutters.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_VIDEO_MEMORY_H
#define WSMOD_D3D11_VIDEO_MEMORY_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

/// Call to learn how much memory the card has that a context draws on. One that is part of the processor has little of
/// its own, and shares the computer's.
///
/// @param context  The game's immediate context.
/// @return So many bytes; 0 if it cannot be told.
[[nodiscard]] uint64_t wsmod_d3d11_video_memory(ID3D11DeviceContext* context);

#endif
