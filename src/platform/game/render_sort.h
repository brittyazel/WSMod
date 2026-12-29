// render_sort - the render queue's items, and how long its sort takes
//
// The game draws most things through a render queue; before it draws a pass, its runner (FUN_1407c2170) sorts the
// pass's item list with FUN_1407c2470(list, sorters, sorter, pass, count) (build 16042): pieces of the list sorted as
// jobs on the game's job system and merged as jobs. What an item has where is here for all that walk those lists. The
// hook keeps, for each thread, how many sorts it ran and how long they took, for timing a pass; it is installed only
// when asked for, and only if the function starts with the bytes this build is known to have.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_RENDER_SORT_H
#define WSMOD_GAME_RENDER_SORT_H

#include <stddef.h>
#include <stdint.h>

// The render queue's layout (build 16042), for the features that walk its lists. The queue holds one list head per
// pass, 8 bytes each from +0 (+0x38 is the runner's bit mask of sorted passes, not a list). An item: the passes it is
// in (a bit mask), its handler (an object embedded in the model renderer, whose vtable's four functions are an unused
// one, sort, can-batch, and draw), where the pointer to it is kept, and the next item (the list's links), and for a
// model's item its model and submesh entry.

/// The render queue's passes: 0 to 6.
constexpr int32_t WSMOD_RENDER_QUEUE_PASSES = 7;
constexpr size_t WSMOD_RENDER_ITEM_MASK = 0x08; ///< uint32: the passes the item is in
constexpr size_t WSMOD_RENDER_ITEM_HANDLER = 0x18; ///< its handler
constexpr size_t WSMOD_RENDER_ITEM_LINK = 0x20; ///< where the pointer to the item is kept
constexpr size_t WSMOD_RENDER_ITEM_NEXT = 0x28; ///< the next item, or nullptr
constexpr size_t WSMOD_RENDER_ITEM_MODEL = 0x30; ///< a model's item: the model
constexpr size_t WSMOD_RENDER_ITEM_SUBMESH = 0x40; ///< a model's item: its submesh entry
/// A handler's draw: the fourth function of its vtable.
constexpr size_t WSMOD_RENDER_HANDLER_DRAW_SLOT = 3;

/// What the calling thread's sorts have added up to since it started.
typedef struct {
    uint64_t calls; ///< calls of the sort
    int64_t ticks; ///< their time, in performance-counter ticks, whoever sorted
} WSModRenderSortTally;

/// Call from a feature's apply to have the sorts timed (wsmod_render_sort_tally).
///
/// @return False if the game's code is not the build this was written for, or cannot be hooked (the reason is in the
///         log): the tally stays zero.
[[nodiscard]] bool wsmod_render_sort_time();

/// Call to read the calling thread's tally, for example before and after a pass, to time its sort.
///
/// @return The calling thread's sorts so far (zero before the hook is installed).
[[nodiscard]] WSModRenderSortTally wsmod_render_sort_tally();

#endif
