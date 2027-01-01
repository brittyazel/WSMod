// window_layout - the fields of the renderer's object for a window (build 16042)
//
// The Direct3D 11 renderer has one for the game's window: FUN_14029d910 makes its swap chain, FUN_14029dec0 the views
// of what the game draws into, FUN_14029e260 shows a frame.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_WINDOW_LAYOUT_H
#define WSMOD_GAME_WINDOW_LAYOUT_H

#include <stddef.h>

/// The swap chain (an IDXGISwapChain*); nullptr without one.
constexpr size_t WSMOD_WINDOW_SWAP_CHAIN = 0x58;
/// What the finished frame is drawn into (an ID3D11Texture2D*, with a reference): the swap chain's first buffer.
constexpr size_t WSMOD_WINDOW_PICTURE = 0x68;
/// The view the game draws into it through (an ID3D11RenderTargetView*, with a reference).
constexpr size_t WSMOD_WINDOW_PICTURE_TARGET = 0x70;

#endif
