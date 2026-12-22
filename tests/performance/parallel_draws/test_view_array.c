// test_view_array.c - host unit tests of `parallel_draws`' `view_array`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_draws/view_array.h"

#include <stdlib.h>
#include <string.h>

static int g_grown; // times the stand-in below ran

/// Lengthens an array as the game's function does: always to a new block, the old one freed, so a thread still
/// reading the old one would read freed memory (AddressSanitizer stops the test).
///
/// @param array  The array.
/// @param count  The slots it gets.
static void grow(WSModViewArray* array, const uint64_t count) {
    void** longer = calloc(count, sizeof *longer);
    if (!longer) {
        abort();
    }
    if (array->views) {
        memcpy(longer, array->views, array->count * sizeof *longer);
    }
    free(array->views);
    array->views = longer;
    array->count = count;
    g_grown++;
}

/// The game's getter: lengthens the array to just past `mip` if it is shorter, and makes the view if there is none.
///
/// @param array  The array.
/// @param mip    The mip level.
/// @return The view.
static void* game_getter(WSModViewArray* array, const uint32_t mip) {
    static char views[64];
    if (array->count <= mip) {
        grow(array, (uint64_t)mip + 1);
    }
    if (!array->views[mip]) {
        array->views[mip] = &views[mip];
    }
    return array->views[mip];
}

/// Every mip level asked for in turn, from the lowest: the array is lengthened once, before it holds a view, so the
/// address a reader took at the first view still holds that view after the last.
static void test_never_moves() {
    WSModViewArray array = {};
    g_grown = 0;
    CHECK(!wsmod_view_array_made(&array, 0));
    wsmod_view_array_reserve(&array, 0, grow);
    void* first = game_getter(&array, 0);
    void* const* read_by_another = array.views;
    for (uint32_t mip = 1; mip < WSMOD_VIEW_ARRAY_SLOTS; mip++) {
        CHECK(!wsmod_view_array_made(&array, mip));
        wsmod_view_array_reserve(&array, mip, grow);
        (void)game_getter(&array, mip);
        CHECK(wsmod_view_array_made(&array, mip));
    }
    CHECK(g_grown == 1);
    CHECK(array.views == read_by_another);
    if (array.views == read_by_another) {
        CHECK(read_by_another[0] == first);
    }
    free(array.views);
}

/// A mip level past the slots is left to the game's getter, and an array long enough is left alone.
static void test_left_alone() {
    WSModViewArray array = {};
    g_grown = 0;
    wsmod_view_array_reserve(&array, WSMOD_VIEW_ARRAY_SLOTS, grow);
    CHECK(g_grown == 0 && array.count == 0);
    grow(&array, 3);
    wsmod_view_array_reserve(&array, 2, grow);
    CHECK(g_grown == 1 && array.count == 3);
    CHECK(!wsmod_view_array_made(&array, 2) && !wsmod_view_array_made(&array, 3));
    free(array.views);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_never_moves();
    test_left_alone();
    return check_report();
}
