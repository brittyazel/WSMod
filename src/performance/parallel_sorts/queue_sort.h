// queue_sort - the render queue's sort of a pass, with each item's sort fields read once
//
// The game sorts a pass's items (FUN_1407c2470) with a comparison that, for two models' items, reads the models'
// materials and asks each material layer's two textures for their identity through virtual calls (FUN_140327690):
// ~35,000 comparisons for ~3,000 items, ~1.1 ms of the main thread a frame in a city even split into jobs. This
// sorts the same list with a stable merge sort over an array of keys made once per item: the fields the game's
// comparison looks at first, in its order, up to and including the layers' textures. Only two items that are equal
// in all of them are compared with the game's comparison itself. The game's sort is stable too (its pieces are
// sorted and merged keeping equal items in order), so the result is the order the game would have made.
//
// The game's comparison for passes 0-4, FUN_1407c23a0(a, b, &pass) (build 16042):
//   item +0x0c (u32), the handler's (item +0x18) +0x08 (u32), the handler's address, then the handler's own
//   comparison (its vtable's second function) when both have the same handler.
// The model handler's comparison, FUN_140327690(handler, pass, a, b), first:
//   the submesh's (item +0x40) +0x20 (s16); the model's (item +0x30) +0x720 (u32); the model's vtable +0x118 (s32);
//   the sign of the model's +0x694 (float); the material entry's (the model's +0x40 -> +0x1f8, + 8, + 0x30 * the
//   submesh's u16 at +0x16) flag 2 and flag 1 of its +0x04 (set: later); its +0x00 (s32); then its layers (count at
//   +0x18, array at +0x20, 0x128 bytes each) in order, each two texture indices (u16 at +0, +2) turned into the
//   texture's identity: the model's +0x420 table (+0x10 + 0x18 * index) -> the texture's vtable +0x40, or ~0 when the
//   index is not below the model data's +0x1c0 count or the table has none; then the layer counts (fewer: earlier);
//   whether the item's +0x48 -> -> u16 at +6 is 2 (then later); the item's +0x54 and +0x58 (u32); then many more
//   fields, left to the game's comparison.
// The other mesh handler's comparison, FUN_1402d2af0, is read whole: the mesh object's (item +0x30) vtable +0x10
// result's +0x18, the object's +0x18, the result's and the object's addresses, then the item's +0x38 -> +0x14 byte.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_SORTS_QUEUE_SORT_H
#define WSMOD_PARALLEL_SORTS_QUEUE_SORT_H

#include <stdint.h>

/// What the sorts did, summed for debug_log_counts.
typedef struct {
    uint64_t sorts; ///< lists sorted
    uint64_t items; ///< their items
    int64_t key_ticks; ///< reading the items' keys, in performance-counter ticks
    uint64_t compares; ///< comparisons made
    uint64_t game_compares; ///< of them, settled by the game's comparison (the keys were equal)
    uint64_t checked; ///< neighbouring pairs checked against the game's comparison
    uint64_t wrong; ///< of them, out of the game's order (or equal items out of their first order)
} WSModQueueSortStats;

/// Call once, from the feature's apply.
///
/// @return False if the game's comparison for passes 0-4, the model handler's or the other mesh handler's is not the
///         build this knows.
[[nodiscard]] bool wsmod_queue_sort_known();

/// Sorts the render queue's item list for one pass, as FUN_1407c2470 would, on the calling thread. One at a time: it
/// keeps its arrays between calls, so the caller makes sure no two threads are in it (or in the check) together.
///
/// @param list    The pass's list head in the queue (the first item; items link through +0x20, where the pointer to
///                them is kept, and +0x28, the next).
/// @param sorter  The pass's comparison, from the game's table: only FUN_1407c23a0 is known.
/// @param pass    What the game passes the comparison (a pointer to the pass's number).
/// @param stats   Receives what it did (added to). May be nullptr.
/// @return False, with the list untouched, if `sorter` is not the known comparison or there is no memory: then sort
///         it the game's way.
[[nodiscard]] bool wsmod_queue_sort(void* list, const void* sorter, void* pass, WSModQueueSortStats* stats);

/// Call right after a wsmod_queue_sort that returned true, before the list changes: checks its order against the
/// game's comparison, pair by pair (~0.2 ms for ~3,000 items).
///
/// @param stats  Receives the pairs checked and those out of order (added to).
void wsmod_queue_sort_check(WSModQueueSortStats* stats);

#endif
