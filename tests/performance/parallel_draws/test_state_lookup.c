// test_state_lookup.c - host unit tests of `parallel_draws`' `state_lookup`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_draws/state_lookup.h"
#include "platform/game/renderer_layout.h"

#include <stdint.h>
#include <string.h>

static constexpr size_t DESCRIPTION[] = {0x1c0c, 0x1c6c, 0x1ce8}; // rasterizer, depth-stencil, blend
static constexpr size_t DESCRIPTION_SIZE = 0x30; // as much of each as the stand-ins below look at
static constexpr size_t BUCKETS = 2;

/// An entry of a map, as the game's are laid out.
typedef struct Entry {
    uint64_t hash;
    struct Entry* next;
    uint8_t description[DESCRIPTION_SIZE];
} Entry;

alignas(16) static uint8_t g_game[WSMOD_RENDERER_SIZE]; // the renderer whose maps are looked in
alignas(16) static uint8_t g_copy[WSMOD_RENDERER_SIZE]; // the one whose flush will run
static Entry* g_buckets[3][BUCKETS];
static Entry g_entries[3];

/// A hash of a description: all alike for descriptions whose bytes add up the same, so that some need the comparison.
///
/// @param description  The description.
/// @return The hash.
static uint64_t hash(const void* description) {
    uint64_t sum = 0;
    for (size_t i = 0; i < DESCRIPTION_SIZE; i++) {
        sum += ((const uint8_t*)description)[i];
    }
    return sum;
}

/// Whether two descriptions are the same.
///
/// @param description  One.
/// @param stored       The other.
/// @return 1 if they are, else 0.
static int32_t equal(const void* description, const void* stored) {
    return memcmp(description, stored, DESCRIPTION_SIZE) == 0;
}

/// Writes an int of a renderer.
///
/// @param renderer  The renderer.
/// @param at        Where in it.
/// @param value     The int.
static void put(uint8_t* renderer, const size_t at, const int32_t value) {
    memcpy(renderer + at, &value, sizeof value);
}

/// Empties both renderers and gives the game's its three maps, with nothing in them.
static void start() {
    memset(g_game, 0, sizeof g_game);
    memset(g_copy, 0, sizeof g_copy);
    memset(g_buckets, 0, sizeof g_buckets);
    memset(g_entries, 0, sizeof g_entries);
    for (size_t i = 0; i < 3; i++) {
        uint8_t* map = g_game + WSMOD_RENDERER_STATE_MAPS[i];
        const uint64_t count = BUCKETS;
        Entry** buckets = g_buckets[i];
        uint64_t (*hash_of)(const void*) = hash;
        int32_t (*same)(const void*, const void*) = equal;
        memcpy(map + 0x08, &count, sizeof count);
        memcpy(map + 0x10, &buckets, sizeof buckets);
        memcpy(map + 0x18, &hash_of, sizeof hash_of);
        memcpy(map + 0x20, &same, sizeof same);
    }
}

/// Adds what the copy's description of a state holds now to the game's map of it.
///
/// @param state  Which: 0 rasterizer, 1 depth-stencil, 2 blend.
static void add(const size_t state) {
    Entry* entry = &g_entries[state];
    memcpy(entry->description, g_copy + DESCRIPTION[state], DESCRIPTION_SIZE);
    entry->hash = hash(entry->description);
    Entry** bucket = &g_buckets[state][entry->hash % BUCKETS];
    entry->next = *bucket;
    *bucket = entry;
}

/// Each dirty state has to be in its own map; one that is not dirty is not looked for.
static void test_each_state() {
    start();
    put(g_copy, DESCRIPTION[0], 7);
    put(g_copy, DESCRIPTION[1], 1); // what the flush makes of it, so that it is looked up as it is
    put(g_copy, DESCRIPTION[2], 9);
    CHECK(wsmod_state_lookup_all_known(g_copy, g_game, 0));
    for (uint32_t state = 0; state < 3; state++) {
        CHECK(!wsmod_state_lookup_all_known(g_copy, g_game, 1u << state));
        add(state);
        CHECK(wsmod_state_lookup_all_known(g_copy, g_game, 1u << state));
        CHECK(wsmod_state_lookup_all_known(g_copy, g_game, 7) == (state == 2));
    }
    // the same hash, another description
    put(g_copy, DESCRIPTION[0], 0);
    put(g_copy, DESCRIPTION[0] + 4, 7);
    CHECK(!wsmod_state_lookup_all_known(g_copy, g_game, 1));
    // behind another entry of its bucket
    Entry other = {.hash = g_entries[2].hash, .next = &g_entries[2]};
    g_buckets[2][other.hash % BUCKETS] = &other;
    CHECK(wsmod_state_lookup_all_known(g_copy, g_game, 4));
}

/// The depth-stencil description is looked up as the flush leaves it: enabled unless it neither tests nor writes, and
/// with stencil on the back face made the front one.
static void test_depth_as_flushed() {
    start();
    put(g_copy, 0x1c70, 1); // writes
    put(g_copy, 0x1c74, 4);
    put(g_copy, 0x1c6c, 1);
    add(1);
    put(g_copy, 0x1c6c, 0); // out of date: the flush sets it
    CHECK(wsmod_state_lookup_all_known(g_copy, g_game, 2));

    start();
    put(g_copy, 0x1c74, 8); // writes nothing and always passes
    add(1);
    put(g_copy, 0x1c6c, 1);
    CHECK(wsmod_state_lookup_all_known(g_copy, g_game, 2));

    start();
    put(g_copy, 0x1c6c, 1);
    put(g_copy, 0x1c78, 1); // stencil on
    for (size_t i = 0; i < 16; i += 4) {
        put(g_copy, 0x1c80 + i, (int32_t)i + 3);
        put(g_copy, 0x1c90 + i, (int32_t)i + 3);
    }
    add(1);
    memset(g_copy + 0x1c90, 0, 16);
    CHECK(wsmod_state_lookup_all_known(g_copy, g_game, 2));

    start();
    put(g_copy, 0x1c6c, 1);
    put(g_copy, 0x1c80, 3); // stencil off: the back face stays another than the front one
    add(1);
    CHECK(wsmod_state_lookup_all_known(g_copy, g_game, 2));
}

/// A map that is not set up holds nothing.
static void test_no_map() {
    start();
    add(0);
    CHECK(wsmod_state_lookup_all_known(g_copy, g_game, 1));
    memset(g_game + WSMOD_RENDERER_STATE_MAPS[0], 0, WSMOD_RENDERER_STATE_MAP_SIZE);
    CHECK(!wsmod_state_lookup_all_known(g_copy, g_game, 1));
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_each_state();
    test_depth_as_flushed();
    test_no_map();
    return check_report();
}
