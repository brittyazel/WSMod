// render_sort - the render queue's sort, shared by the features that want a say in it
//
// The game draws most things through a render queue; before it draws a pass, its runner (FUN_1407c2170) sorts the
// pass's item list with FUN_1407c2470(list, sorters, sorter, pass, count) (build 16042): pieces of the list sorted as
// jobs on the game's job system and merged as jobs. This module owns the single hook on that sort, so several
// features can act on it without hooking the same function twice: each registers a handler, the handlers run in the
// order they were registered until one deals with the list, and if none does the game sorts it. It also keeps, for
// each thread, how many sorts it ran and how long they took (whoever sorted), for timing a pass. The hook is
// installed only if the function starts with the bytes this build is known to have.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_RENDER_SORT_H
#define WSMOD_GAME_RENDER_SORT_H

#include <stddef.h>
#include <stdint.h>

/// One feature's say over the render queue's sort.
typedef struct WSModRenderSortHandler {
    /// Runs for each call of the sort, on the thread that calls it (it may be any), until a handler returns true.
    ///
    /// @param context  The `context` field below.
    /// @param list     The pass's item list (the queue's head for it): the first item; items link through +0x20
    ///                 (where the pointer to them is kept) and +0x28 (the next).
    /// @param sorters  The game's table of comparisons, one for each pass.
    /// @param sorter   This pass's comparison.
    /// @param pass     What the game passes the comparison: a pointer to the pass's number.
    /// @param count    The queue's item count for the pass.
    /// @return True if it dealt with the list: sorted it as the game would have, or chose to leave it as it is. The
    ///         later handlers and the game's sort are then skipped.
    bool (*sort)(void* context, void* list, void* sorters, void* sorter, void* pass, int64_t count);

    void* context; ///< Passed to `sort`.
} WSModRenderSortHandler;

/// How many handlers can be registered.
constexpr size_t WSMOD_MAX_RENDER_SORT_HANDLERS = 4;

/// What the calling thread's sorts have added up to since it started.
typedef struct {
    uint64_t calls; ///< calls of the sort
    int64_t ticks; ///< their time, in performance-counter ticks, whoever sorted
} WSModRenderSortTally;

/// Call to check, before hooking anything, that the render queue's sort is the build this was written for.
///
/// @return True if its first bytes are what this build has.
[[nodiscard]] bool wsmod_render_sort_known();

/// Call from a feature's apply to have a say over every call of the render queue's sort. The first call installs the
/// hook. The handler is copied, so it can live on the stack. Handlers run in the order they were registered.
///
/// @param handler  The function to run.
/// @return False if the game's code is not the build this was written for, if the hook cannot be installed, or if
///         there are already WSMOD_MAX_RENDER_SORT_HANDLERS handlers. The reason is in the log; the game is untouched.
[[nodiscard]] bool wsmod_render_sort_handle(const WSModRenderSortHandler* handler);

/// Call to read the calling thread's tally, for example before and after a pass, to time its sort.
///
/// @return The calling thread's sorts so far (zero before the hook is installed).
[[nodiscard]] WSModRenderSortTally wsmod_render_sort_tally();

#endif
