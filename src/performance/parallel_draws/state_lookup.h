// state_lookup - whether the renderer's state flush will find what it looks up. Pure C (host-testable).
//
// Before a draw the flush (FUN_140279030, build 16042) looks the rasterizer, depth-stencil, and blend states its cache
// wants up in three hash maps, and adds any it has not made yet. This looks first, the way the flush does: with the
// maps' own hash and compare functions.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_STATE_LOOKUP_H
#define WSMOD_PARALLEL_DRAWS_STATE_LOOKUP_H

#include <stdint.h>

/// The bits of WSMOD_RENDERER_DIRTY that make the flush look a state up; without them it touches no map.
constexpr uint32_t WSMOD_STATE_OBJECTS_DIRTY = 0x7;

/// Call with the lock that whoever adds to the maps holds, shared at least, to learn whether the flush only reads them.
/// It first makes the changes to the renderer's depth-stencil description that the flush makes before it looks (the
/// flush makes them again).
///
/// @param renderer  The renderer whose flush will run, a copy or the game's own: what it wants is looked up.
/// @param maps      The renderer whose maps are looked in.
/// @param dirty     The first one's dirty bits.
/// @return True if every state it will look up is there.
[[nodiscard]] bool wsmod_state_lookup_all_known(uint8_t* renderer, const uint8_t* maps, uint32_t dirty);

#endif
