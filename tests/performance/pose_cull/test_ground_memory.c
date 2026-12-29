// test_ground_memory.c - host unit tests of `pose_cull`'s `ground_memory`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/pose_cull/ground_memory.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static WSModGroundMemory g_memory;
static const int g_scene = 0;
static const int g_other_scene = 0;

/// Asks for the height at a place.
///
/// @param x       The place.
/// @param y       Its height.
/// @param z       The place.
/// @param now_ms  The time.
/// @return It; NAN if it is not known.
static float height_at(const float x, const float y, const float z, const uint32_t now_ms) {
    const float at[3] = {x, y, z};
    float height;
    return wsmod_ground_memory_find(&g_memory, wsmod_ground_memory_mark(&g_scene, at), now_ms, &height) ? height : NAN;
}

/// Known at the place and a few millimeters beside it, not 3 cm off, nor higher up, nor in another scene.
static void test_place() {
    const float at[3] = {4095.071f, -796.19f, -2386.051f};
    const uint64_t mark = wsmod_ground_memory_mark(&g_scene, at);
    CHECK(isnan(height_at(at[0], at[1], at[2], 5000)));
    wsmod_ground_memory_keep(&g_memory, mark, 5000, -797.5f);
    CHECK(height_at(at[0], at[1], at[2], 5000) == -797.5f);
    CHECK(height_at(at[0] + 0.003f, at[1], at[2] - 0.003f, 5100) == -797.5f);
    CHECK(isnan(height_at(at[0] + 0.03f, at[1], at[2], 5100)) && isnan(height_at(at[0], at[1], at[2] - 0.03f, 5100)));
    CHECK(isnan(height_at(at[0], at[1] + 0.06f, at[2], 5100)) && isnan(height_at(at[2], at[1], at[0], 5100)));
    float height;
    CHECK(!wsmod_ground_memory_find(&g_memory, wsmod_ground_memory_mark(&g_other_scene, at), 5100, &height));
}

/// Good for a second, no longer than one and a half, also across the clock's wrap; and different places run out at
/// different times.
static void test_age() {
    unsigned after_1200 = 0;
    for (int i = 0; i < 100; i++) {
        const float at[3] = {(float)i, 10.0f, 7.0f};
        const uint32_t start = UINT32_MAX - 300;
        wsmod_ground_memory_keep(&g_memory, wsmod_ground_memory_mark(&g_scene, at), start, (float)i);
        CHECK(height_at(at[0], at[1], at[2], start + 999) == (float)i);
        after_1200 += isnan(height_at(at[0], at[1], at[2], start + 1200)) ? 0 : 1;
        CHECK(isnan(height_at(at[0], at[1], at[2], start + 1512)));
    }
    CHECK(after_1200 > 30 && after_1200 < 90);
}

/// Places that are none are not kept, and an empty memory knows none.
static void test_no_place() {
    const float places[][3] = {{NAN, 0, 0}, {0, INFINITY, 0}, {0, 0, 21000.0f}, {0, -3100.0f, 0}};
    for (size_t i = 0; i < sizeof places / sizeof places[0]; i++) {
        CHECK(wsmod_ground_memory_mark(&g_scene, places[i]) == 0);
        wsmod_ground_memory_keep(&g_memory, 0, 1, 1.0f);
        CHECK(isnan(height_at(places[i][0], places[i][1], places[i][2], 1)));
    }
    static WSModGroundMemory empty;
    const float at[3] = {0};
    float height;
    CHECK(!wsmod_ground_memory_find(&empty, wsmod_ground_memory_mark(&g_scene, at), 0, &height));
}

/// For qsort: marks by their value.
///
/// @param first   A mark.
/// @param second  Another.
/// @return Below, at, or above 0 as `first` is below, at, or above `second`.
static int by_value(const void* first, const void* second) {
    const uint64_t x = *(const uint64_t*)first;
    const uint64_t y = *(const uint64_t*)second;
    return x < y ? -1 : x > y;
}

/// No two of a million places close together have the same mark.
static void test_marks() {
    static constexpr size_t SIDE = 100;
    static uint64_t marks[SIDE * SIDE * SIDE];
    size_t count = 0;
    for (size_t x = 0; x < SIDE; x++) {
        for (size_t y = 0; y < SIDE; y++) {
            for (size_t z = 0; z < SIDE; z++) {
                const float at[3] = {((float)x + 0.5f) * 0.02f, ((float)y + 0.5f) * 0.05f, ((float)z + 0.5f) * 0.02f};
                marks[count] = wsmod_ground_memory_mark(&g_scene, at);
                count++;
            }
        }
    }
    qsort(marks, count, sizeof marks[0], by_value);
    size_t same = 0;
    for (size_t i = 1; i < count; i++) {
        same += marks[i] == marks[i - 1] ? 1 : 0;
    }
    CHECK(same == 0);
}

static atomic_uint g_wrong; ///< Heights the threads found that were another place's.
static atomic_uint g_found; ///< Heights they found.

/// Keeps and asks for places that all share two entries with the other threads', each place's height being told by its
/// mark: whatever is found must be that.
///
/// @param context  A number for the thread, which its random ones start from.
/// @return nullptr.
static void* hammer(void* context) {
    uint32_t state = (uint32_t)(uintptr_t)context;
    for (int i = 0; i < 2000000; i++) {
        state = state * 1664525u + 1013904223u;
        const uint64_t mark = ((uint64_t)(state >> 8 & 63) + 1) * WSMOD_GROUND_MEMORY_ENTRIES + (state >> 20 & 1);
        const float expected = (float)(mark / WSMOD_GROUND_MEMORY_ENTRIES);
        float height;
        if ((state >> 24 & 3) == 0) {
            wsmod_ground_memory_keep(&g_memory, mark, 100, expected);
        }
        else if (wsmod_ground_memory_find(&g_memory, mark, 100, &height)) {
            atomic_fetch_add(&g_found, 1);
            atomic_fetch_add(&g_wrong, height == expected ? 0 : 1);
        }
    }
    return nullptr;
}

/// Four threads at the same two entries: never another place's height.
static void test_threads() {
    pthread_t threads[4];
    for (uintptr_t i = 0; i < 4; i++) {
        CHECK(pthread_create(&threads[i], nullptr, hammer, (void*)(i * 7919 + 1)) == 0);
    }
    for (size_t i = 0; i < 4; i++) {
        pthread_join(threads[i], nullptr);
    }
    CHECK(g_wrong == 0 && g_found > 1000);
    if (g_wrong != 0) {
        printf("%u of %u were another place's\n", g_wrong, g_found);
    }
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_place();
    test_age();
    test_no_place();
    test_marks();
    test_threads();
    return check_report();
}
