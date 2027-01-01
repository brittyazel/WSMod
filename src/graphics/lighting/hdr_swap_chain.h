// hdr_swap_chain - the swap chain, set up for one of the three ways frames are shown (hdr_sizes.h)
//
// Each way has a format for the buffers and a color space, one table row each. Nothing else of `lighting` knows them.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_HDR_SWAP_CHAIN_H
#define WSMOD_LIGHTING_HDR_SWAP_CHAIN_H

#include "hdr_look.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call for what a way is called in the log.
///
/// @param way  WSMOD_SHOWN_...
/// @return Its name.
[[nodiscard]] const char* wsmod_hdr_way_name(uint32_t way);

/// Call to learn whether a swap chain's format is one that this gave it, and not the game's.
///
/// @param format  The format.
/// @return True if so.
[[nodiscard]] bool wsmod_hdr_format_is_ours(DXGI_FORMAT format);

/// Call to give a swap chain's buffers the format of a way. Nothing may use them.
///
/// @param swap_chain  The swap chain.
/// @param way         WSMOD_SHOWN_...
/// @return An HRESULT; if it failed they are as they were.
[[nodiscard]] HRESULT wsmod_hdr_swap_chain_fit(IDXGISwapChain* swap_chain, uint32_t way);

/// Call between two frames to have a swap chain show frames some way: its format, and then its color space.
///
/// @param swap_chain  The swap chain.
/// @param look        How; its brightest is said to a Linux desktop.
/// @param wine        The system is Wine.
/// @return False if it cannot. Its format may be another then: call again with another way.
[[nodiscard]] bool wsmod_hdr_swap_chain_use(IDXGISwapChain* swap_chain, const WSModHdrLook* look, bool wine);

#endif
