// scene_sort.c - the scene's two list sorts on the calling thread (see scene_sort.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "scene_sort.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"

#include <windows.h>

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

// RVAs from the decompilation of build 16042, each with the bytes expected there. The two sorts begin alike; each is
// told by the instruction at +0x3f that loads its link offset.
static constexpr uint32_t SORT_70_RVA = 0x370f00;
static constexpr uint32_t SORT_588_RVA = 0x371550;
#define SORT_START "4C 89 4C 24 20 48 89 54 24 10 48 89 4C 24 08 55 48 8D 6C 24 B1 48 81 EC B0 00 00 00"
static constexpr uint32_t LINK_LOAD_OFFSET = 0x3f;
#define SORT_70_LINK_LOAD "41 BA 70 00 00 00"
#define SORT_588_LINK_LOAD "41 BA 88 05 00 00"
static constexpr uint32_t LIST_SORT_RVA = 0x370b30;
#define LIST_SORT_START "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 48 89 4C 24 08 57 41 54"

static constexpr size_t LINK_70 = 0x70;
static constexpr size_t LINK_588 = 0x588;

/// A scene list's comparison, as the game's sorts call it.
///
/// @param a        An item.
/// @param b        Another.
/// @param context  Always nullptr from the game's sorts.
/// @return Above 0 if b goes first, else a does.
typedef int32_t SceneCompare(void* a, void* b, void* context);

/// One of the two scene sorts (FUN_140370f00, FUN_140371550).
///
/// @param list     The list's head: a pointer to its first item.
/// @param unused   Not read.
/// @param compare  The comparison.
/// @param context  Not read (the comparisons get nullptr).
/// @param count    The list's length, or 0 to count it (it only decides how many pieces the game cuts).
typedef void SceneSort(void** list, void* unused, SceneCompare* compare, void* context, int64_t count);

/// The game's list sort (FUN_140370b30): a bottom-up merge sort that keeps equal items in order.
///
/// @param list     The list's head.
/// @param link     Where the items keep their links.
/// @param compare  The comparison.
/// @param context  Passed to the comparison.
typedef void ListSort(void** list, int64_t link, SceneCompare* compare, void* context);

static SceneSort sort_70_detour;
static SceneSort sort_588_detour;

static SceneSort* g_real_sort_70;
static SceneSort* g_real_sort_588;
static ListSort* g_list_sort;

static atomic_bool g_off;
static bool g_count;
static bool g_check;
static DWORD g_first_thread; ///< the thread that started the game (the one that renders)

// the counts since the last wsmod_scene_sort_take_stats
static atomic_uint g_sorts, g_sorts_off_main, g_most_items, g_left;
static atomic_ullong g_items, g_checked, g_wrong, g_broken;
static atomic_llong g_ticks, g_longest_ticks;

/// Raises a maximum kept in an atomic.
///
/// @param maximum  The maximum.
/// @param value    A new value.
static void raise_to(atomic_llong* maximum, const int64_t value) {
    int64_t seen = atomic_load_explicit(maximum, memory_order_relaxed);
    while (value > seen && !atomic_compare_exchange_weak(maximum, &seen, value)) {}
}

/// Walks a sorted list: counts its items and, with debug_check, checks each neighbouring pair against the comparison
/// and each item's back link.
///
/// @param list     The list's head.
/// @param link     Where the items keep their links.
/// @param compare  The comparison.
/// @return The number of items.
static uint32_t walk(void** list, const size_t link, SceneCompare* compare) {
    uint32_t items = 0;
    uint64_t wrong = 0;
    uint64_t broken = 0;
    void** expected_back = list; // the pointer that should point at the next item
    uint8_t* previous = nullptr;
    for (uint8_t* item = *list; item != nullptr; item = *(uint8_t**)(item + link + 8)) {
        items++;
        if (g_check) {
            if (*(void***)(item + link) != expected_back) {
                broken++;
            }
            if (previous != nullptr && compare(previous, item, nullptr) > 0) {
                wrong++;
            }
            expected_back = (void**)(item + link + 8);
            previous = item;
        }
    }
    if (g_check) {
        atomic_fetch_add_explicit(&g_checked, items > 0 ? items - 1 : 0, memory_order_relaxed);
        atomic_fetch_add_explicit(&g_wrong, wrong, memory_order_relaxed);
        atomic_fetch_add_explicit(&g_broken, broken, memory_order_relaxed);
    }
    return items;
}

/// Sorts a list with the game's list sort on this thread (or leaves it to the game's sort when off), and counts.
///
/// @param real     The game's sort, for when off.
/// @param link     The list's link offset.
/// @param list     Passed through.
/// @param unused   Passed through.
/// @param compare  Passed through.
/// @param context  Passed through.
/// @param count    Passed through.
static void sort_here(SceneSort* real, const size_t link, void** list, void* unused, SceneCompare* compare,
                      void* context, const int64_t count) {
    if (atomic_load_explicit(&g_off, memory_order_relaxed)) {
        if (g_count) {
            atomic_fetch_add_explicit(&g_left, 1, memory_order_relaxed);
        }
        real(list, unused, compare, context, count);
        return;
    }
    if (*list == nullptr) {
        return;
    }
    if (!g_count && !g_check) {
        g_list_sort(list, (int64_t)link, compare, nullptr);
        return;
    }
    const int64_t start = wsmod_clock_ticks();
    g_list_sort(list, (int64_t)link, compare, nullptr);
    const int64_t took = wsmod_clock_ticks() - start;
    const uint32_t items = walk(list, link, compare); // after the timing: it is not part of the sort
    if (g_count) {
        atomic_fetch_add_explicit(&g_sorts, 1, memory_order_relaxed);
        if (GetCurrentThreadId() != g_first_thread) {
            atomic_fetch_add_explicit(&g_sorts_off_main, 1, memory_order_relaxed);
        }
        atomic_fetch_add_explicit(&g_items, items, memory_order_relaxed);
        atomic_fetch_add_explicit(&g_ticks, took, memory_order_relaxed);
        raise_to(&g_longest_ticks, took);
        uint32_t most = atomic_load_explicit(&g_most_items, memory_order_relaxed);
        while (items > most && !atomic_compare_exchange_weak(&g_most_items, &most, items)) {}
    }
}

/// Replacement for FUN_140370f00 (items linked at +0x70).
///
/// @param list     Passed through.
/// @param unused   Passed through.
/// @param compare  Passed through.
/// @param context  Passed through.
/// @param count    Passed through.
static void sort_70_detour(void** list, void* unused, SceneCompare* compare, void* context, const int64_t count) {
    sort_here(g_real_sort_70, LINK_70, list, unused, compare, context, count);
}

/// Replacement for FUN_140371550 (items linked at +0x588).
///
/// @param list     Passed through.
/// @param unused   Passed through.
/// @param compare  Passed through.
/// @param context  Passed through.
/// @param count    Passed through.
static void sort_588_detour(void** list, void* unused, SceneCompare* compare, void* context, const int64_t count) {
    sort_here(g_real_sort_588, LINK_588, list, unused, compare, context, count);
}

/// Checks the bytes of both sorts, their link-offset loads and the list sort.
bool wsmod_scene_sort_known() {
    return wsmod_game_image_matches_pattern(SORT_70_RVA, SORT_START) &&
        wsmod_game_image_matches_pattern(SORT_588_RVA, SORT_START) &&
        wsmod_game_image_matches_pattern(SORT_70_RVA + LINK_LOAD_OFFSET, SORT_70_LINK_LOAD) &&
        wsmod_game_image_matches_pattern(SORT_588_RVA + LINK_LOAD_OFFSET, SORT_588_LINK_LOAD) &&
        wsmod_game_image_matches_pattern(LIST_SORT_RVA, LIST_SORT_START);
}

/// Finds the list sort, then hooks both sorts.
bool wsmod_scene_sort_install(const bool count, const bool check) {
    g_list_sort = wsmod_game_image_rva_to_ptr(LIST_SORT_RVA, 1);
    if (g_list_sort == nullptr) {
        return false;
    }
    g_count = count;
    g_check = check;
    g_first_thread = GetCurrentThreadId();
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, SORT_70_RVA, (void*)sort_70_detour, (void**)&g_real_sort_70);
    wsmod_hook_list_add(&hooks, SORT_588_RVA, (void*)sort_588_detour, (void**)&g_real_sort_588);
    return wsmod_hook_list_install(&hooks, "parallel_sorts");
}

/// Sets the flag the detours read.
void wsmod_scene_sort_set_off(const bool off) {
    atomic_store_explicit(&g_off, off, memory_order_relaxed);
}

/// Swaps each count for 0.
void wsmod_scene_sort_take_stats(WSModSceneSortStats* out) {
    out->sorts = atomic_exchange_explicit(&g_sorts, 0, memory_order_relaxed);
    out->sorts_off_main = atomic_exchange_explicit(&g_sorts_off_main, 0, memory_order_relaxed);
    out->items = atomic_exchange_explicit(&g_items, 0, memory_order_relaxed);
    out->most_items = atomic_exchange_explicit(&g_most_items, 0, memory_order_relaxed);
    out->ms = wsmod_clock_ms(atomic_exchange_explicit(&g_ticks, 0, memory_order_relaxed));
    out->longest_ms = wsmod_clock_ms(atomic_exchange_explicit(&g_longest_ticks, 0, memory_order_relaxed));
    out->left = atomic_exchange_explicit(&g_left, 0, memory_order_relaxed);
    out->checked = atomic_exchange_explicit(&g_checked, 0, memory_order_relaxed);
    out->wrong = atomic_exchange_explicit(&g_wrong, 0, memory_order_relaxed);
    out->broken = atomic_exchange_explicit(&g_broken, 0, memory_order_relaxed);
}
