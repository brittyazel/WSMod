// offscreen - the batches of models that draw into targets of their own. Pure C (host-testable).
//
// In pass 0 the model draw (FUN_1403283c0, build 16042) takes a branch of its own when the handler's owner has bit 0 of
// +0x570 set and the batch's first item is of kind 1: it pushes the renderer's render-target state (slots 63 and 64),
// draws into targets of its own, and pops it (slots 84, 69, 68). Those stacks are lists linked through the renderer
// (+0x2190, +0x2198) that a copy shares with the game's renderer, and slot 84 touches shared render targets and a
// global counter: on a copy they corrupt the game's lists, and it crashes later in its render-target code.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_OFFSCREEN_H
#define WSMOD_PARALLEL_DRAWS_OFFSCREEN_H

/// Call to learn whether the model draw takes that branch for a batch of pass 0: the game must then draw it itself.
///
/// @param handler  The batch's handler.
/// @param item     Its first item.
/// @param helper   The renderer's helper, or nullptr.
/// @return True if it does; also when the owner's bit is set but what the kind is read from is missing.
[[nodiscard]] bool wsmod_offscreen_batch(const void* handler, const void* item, const void* helper);

#endif
