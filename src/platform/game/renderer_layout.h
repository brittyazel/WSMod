// renderer_layout - the game's renderer and its helper: where they are, and what is where in them
//
// For the features that read or copy the renderer (C_140b61270, the D3D11 wrapper, build 16042), written down once.
// parallel_draws/renderer_copy.h says what the parts are and what becomes of each in a copy.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_RENDERER_LAYOUT_H
#define WSMOD_GAME_RENDERER_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

/// PTR_140c65670: the renderer.
constexpr uint32_t WSMOD_RENDERER_POINTER_RVA = 0xc65670;
/// PTR_140c65688: its helper (C_140b60750), which sets up what many draws share.
constexpr uint32_t WSMOD_RENDERER_HELPER_POINTER_RVA = 0xc65688;
/// The renderer's vtable, how many methods it has, and the object's size.
constexpr uint32_t WSMOD_RENDERER_VTABLE_RVA = 0xb61270;
constexpr size_t WSMOD_RENDERER_SLOTS = 95;
constexpr size_t WSMOD_RENDERER_SIZE = 0x21e0;

/// Its running counts of draws, primitives, and the like: a table of uint32_t with a row of six for each topology
/// (triangle lists are the fourth row, the strips that particles are drawn as the fifth). A later pass reads them: with
/// the recorded draws missing, the models of the main scene came out black.
constexpr size_t WSMOD_RENDERER_COUNTS_AT = 0x428;
constexpr size_t WSMOD_RENDERER_COUNTS = 5 * 6;

constexpr size_t WSMOD_RENDERER_DEVICE = 0x18c0; ///< ID3D11Device*
constexpr size_t WSMOD_RENDERER_CONTEXT = 0x18d0; ///< ID3D11DeviceContext*: the immediate context
constexpr size_t WSMOD_RENDERER_CONTEXT1 = 0x18d8; ///< ID3D11DeviceContext1*: the same context
constexpr size_t WSMOD_RENDERER_LOCK = 0x18e0; ///< its lock: owner thread, count, waiters, event (4 x 8 bytes)
constexpr size_t WSMOD_RENDERER_CBUFFER_OFFSETS = 0x1924; ///< int: constants are bound at offsets
constexpr size_t WSMOD_RENDERER_CBUFFER_REBIND = 0x1940; ///< int: 0 = unbind a slot before binding it at an offset

/// The base class's own lock, laid out as WSMOD_RENDERER_LOCK.
constexpr size_t WSMOD_RENDERER_BASE_LOCK = 0x18;
/// Two dynamic buffers that draws write their own points and indices into, a draw after the other (slots 28 to 31,
/// FUN_14027cc60 to FUN_14027d3d0). Of each: the ID3D11Buffer*, where the next draw writes (uint32_t; at 0 it is mapped
/// with DISCARD, else with NO_OVERWRITE), and its size (uint32_t; more than that for one draw is refused).
constexpr size_t WSMOD_RENDERER_POINTS = 0x1fb0;
constexpr size_t WSMOD_RENDERER_POINTS_NEXT = 0x1fc4;
constexpr size_t WSMOD_RENDERER_POINTS_SIZE = 0x1fc8;
constexpr size_t WSMOD_RENDERER_INDICES = 0x1fd0;
constexpr size_t WSMOD_RENDERER_INDICES_NEXT = 0x1fe0;
constexpr size_t WSMOD_RENDERER_INDICES_SIZE = 0x1fe4;

/// The depth target set now, whether or not a draw has bound it yet: a node of a list of them
/// (parallel_draws/offscreen), and in that its ID3D11DepthStencilView*, nullptr for none.
constexpr size_t WSMOD_RENDERER_DEPTH_TARGET = 0x2198;
constexpr size_t WSMOD_DEPTH_TARGET_VIEW = 0x20;

/// uint32_t: what has changed since the last draw. Bits 1, 2, and 4: the rasterizer, depth-stencil, and blend states.
constexpr size_t WSMOD_RENDERER_DIRTY = 0x1c08;
/// The three maps of those states' D3D11 objects, in the order of the bits, each a header of
/// WSMOD_RENDERER_STATE_MAP_SIZE bytes.
constexpr size_t WSMOD_RENDERER_STATE_MAP_COUNT = 3;
constexpr size_t WSMOD_RENDERER_STATE_MAPS[WSMOD_RENDERER_STATE_MAP_COUNT] = {0x1c38, 0x1ca0, 0x1df0};
constexpr size_t WSMOD_RENDERER_STATE_MAP_SIZE = 0x28;
/// The default vertex shader, which its shader flush loads from disk the first time it needs it.
constexpr size_t WSMOD_RENDERER_DEFAULT_VS = 0x2008;

#endif
