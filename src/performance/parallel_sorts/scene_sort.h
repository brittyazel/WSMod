// scene_sort - the scene's two list sorts, done on the calling thread without the game's jobs
//
// Two of the scene's lists are sorted every frame by the same job-based list sort the render queue uses (build 16042):
// FUN_140370f00 (items linked at +0x70, called by FUN_140362750 with the comparison FUN_14038aa00) and FUN_140371550
// (linked at +0x588, called by FUN_140359e70 with FUN_1403838d0). A list of more than 64 items is cut into up to as
// many pieces as the job system has workers; each piece is sorted as a job (FUN_140370c60 -> FUN_140370b30) and the
// pieces are merged pairwise as jobs (FUN_140370e20 -> FUN_140370d30), ~15 jobs a sort, each through the job system's
// global lock; the caller then waits for the last. Counted 2026-12-19: ~2,800 such jobs a second in a busy city spot.
//
// The comparisons are a few integer and float fields per pair, so the jobs cost far more than the sorting. This sorts
// the whole list with the game's own FUN_140370b30 on the calling thread, as the game does for a list of 64 items or
// fewer: a bottom-up merge sort that keeps equal items in order, as the game's pieces and merges do, so the order is
// the game's. The comparisons get a null context, as the game's sorts give them.
//
// Each list is linked through two pointers at the link offset: the address of the pointer that points to the item
// (the list's head, or the previous item's "next"), then the next item.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_SORTS_SCENE_SORT_H
#define WSMOD_PARALLEL_SORTS_SCENE_SORT_H

#include <stdint.h>

/// What the scene sorts did, for debug_log_counts (since the last wsmod_scene_sort_take_stats).
typedef struct {
    uint32_t sorts;          ///< lists sorted here
    uint32_t sorts_off_main; ///< of them, on a thread other than the one that started the game
    uint64_t items;          ///< their items
    uint32_t most_items;     ///< the longest list's
    double ms;               ///< time spent sorting
    double longest_ms;       ///< the longest sort
    uint32_t left;           ///< sorts left to the game (off switch)
    uint64_t checked;        ///< neighbouring pairs checked (debug_check)
    uint64_t wrong;          ///< of them, out of the comparison's order
    uint64_t broken;         ///< items whose back link did not point at the link before them
} WSModSceneSortStats;

/// Call once, from the feature's apply.
///
/// @return False if either sort, or the list sort they call, is not the build this knows.
[[nodiscard]] bool wsmod_scene_sort_known();

/// Call once, after wsmod_scene_sort_known, to hook the two sorts.
///
/// @param count  Keep the counts for wsmod_scene_sort_take_stats (debug_log_counts).
/// @param check  Check each sorted list's order and links (debug_check).
/// @return False if a hook could not be installed (then neither is: the game sorts as before).
[[nodiscard]] bool wsmod_scene_sort_install(bool count, bool check);

/// Call to leave the sorts to the game (the feature's off switch), or to take them back.
///
/// @param off  True: the game sorts, with its jobs.
void wsmod_scene_sort_set_off(bool off);

/// Call to read the counts since the last call, and start again from 0.
///
/// @param out  Receives them.
void wsmod_scene_sort_take_stats(WSModSceneSortStats* out);

#endif
