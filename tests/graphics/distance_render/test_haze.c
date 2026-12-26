// test_haze.c - host unit tests of `distance_render`'s `haze`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/haze.h"

#include <math.h>
#include <string.h>

// a scene's block, in floats: shadow lift, the haze, the fade at the view distance, under water
static constexpr size_t LIFT = 0xad;
static constexpr size_t START = 0xae;
static constexpr size_t END = 0xaf;
static constexpr size_t EDGE_START = 0xbb;
static constexpr size_t EDGE_END = 0xbc;
static constexpr size_t WATER = 0xbd;

/// Fills a block with the game's own haze at a view distance of 600 m, and numbers of its own everywhere else.
///
/// @param block  Receives it.
/// @param start  Where the haze starts.
/// @param end    And is complete.
static void fill(float block[WSMOD_SUN_BLOCK_FLOATS], const float start, const float end) {
    for (size_t i = 0; i < WSMOD_SUN_BLOCK_FLOATS; i++) {
        block[i] = 1.0f + (float)i;
    }
    block[LIFT] = 0.0f;
    block[START] = start;
    block[END] = end;
    block[EDGE_START] = 450.0f;
    block[EDGE_END] = 600.0f;
    block[WATER] = 0.0f;
}

/// What a haze hides, as the game's shaders have it.
///
/// @param block     The block.
/// @param distance  How far away, in metres.
/// @return The share, 0 to 1.
static float hidden(const float block[WSMOD_SUN_BLOCK_FLOATS], const float distance) {
    const WSModHazeThickness haze = wsmod_haze_thickness(block);
    return fminf((1.0f - exp2f(-(distance * distance + distance) * haze.per_m2)) * haze.full, 1.0f);
}

/// The game's haze is complete a little behind the view distance; that becomes thin, the fade there goes, and
/// everything else stays.
static void test_away() {
    float block[WSMOD_SUN_BLOCK_FLOATS];
    fill(block, 50.0f, 700.0f);
    CHECK(hidden(block, 600.0f) > 0.85f && hidden(block, 700.0f) > 0.99f);
    wsmod_haze_thin(block, true);
    CHECK(fabsf(hidden(block, 1000.0f) - 0.64f) < 0.01f && hidden(block, 600.0f) < 0.32f);
    CHECK(hidden(block, 450.0f) < 0.2f);
    CHECK(block[EDGE_START] >= block[EDGE_END] && block[EDGE_END] == 600.0f); // as the game takes no fade
    float before[WSMOD_SUN_BLOCK_FLOATS];
    fill(before, 50.0f, 700.0f);
    block[START] = before[START];
    block[END] = before[END];
    block[EDGE_START] = before[EDGE_START];
    CHECK(memcmp(block, before, sizeof block) == 0);

    fill(block, 3000.0f, 9000.0f); // thinner than ours
    wsmod_haze_thin(block, true);
    CHECK(hidden(block, 1000.0f) < 0.05f);
}

/// Without land behind the view distance the world goes on fading into the sky there.
static void test_no_land() {
    float block[WSMOD_SUN_BLOCK_FLOATS];
    fill(block, 50.0f, 700.0f);
    wsmod_haze_thin(block, false);
    CHECK(block[EDGE_START] == 450.0f && block[EDGE_END] == 600.0f && hidden(block, 600.0f) < 0.32f);
}

/// A room seen from outside is as clear as what is around it; without land its haze is the game's, and a fog of its own
/// always is.
static void test_room() {
    float room[WSMOD_SUN_BLOCK_FLOATS];
    float outdoors[WSMOD_SUN_BLOCK_FLOATS];
    fill(outdoors, 50.0f, 700.0f);
    fill(room, 50.0f, 700.0f);
    room[LIFT] = 1.0f;
    wsmod_haze_thin(outdoors, true);
    wsmod_haze_thin(room, true);
    CHECK(room[EDGE_START] >= room[EDGE_END]);
    room[LIFT] = outdoors[LIFT];
    CHECK(memcmp(room, outdoors, sizeof room) == 0);

    static const struct {
        float end;
        bool land;
    } kept[] = {{700.0f, false}, {400.0f, true}};
    for (size_t i = 0; i < sizeof kept / sizeof kept[0]; i++) {
        float before[WSMOD_SUN_BLOCK_FLOATS];
        fill(before, 50.0f, kept[i].end);
        before[LIFT] = 1.0f;
        memcpy(room, before, sizeof room);
        wsmod_haze_thin(room, kept[i].land);
        CHECK(memcmp(room, before, sizeof room) == 0);
    }
}

/// What stays as it is: a place's own fog, the haze under water, and none.
static void test_kept() {
    static const struct {
        float start;
        float end;
        float lift; ///< 1: indoors.
        float water; ///< 1: under water.
    } cases[] = {{50, 400, 1, 0}, {50, 700, 0, 1}, {0, 55, 0, 0}, {0, 500, 0, 0}, {50, 0, 0, 0}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        float before[WSMOD_SUN_BLOCK_FLOATS];
        fill(before, cases[i].start, cases[i].end);
        before[LIFT] = cases[i].lift;
        before[WATER] = cases[i].water;
        float block[WSMOD_SUN_BLOCK_FLOATS];
        memcpy(block, before, sizeof block);
        wsmod_haze_thin(block, true);
        CHECK(memcmp(block, before, sizeof block) == 0);
    }
}

/// From a fog to the ordinary haze (the weather turning, say) there is less and less of both, without a jump.
static void test_between() {
    float last_hidden = 2.0f;
    float last_edge = 0.0f;
    for (float end = 500.0f; end <= 700.0f; end += 5.0f) {
        float block[WSMOD_SUN_BLOCK_FLOATS];
        fill(block, 0.0f, end);
        wsmod_haze_thin(block, true);
        const float now = hidden(block, 600.0f);
        CHECK(now <= last_hidden && (last_hidden > 1.0f || last_hidden - now < 0.2f));
        CHECK(block[EDGE_START] >= last_edge);
        last_hidden = now;
        last_edge = block[EDGE_START];
    }
    CHECK(last_hidden < 0.32f && last_edge == 600.0f);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_away();
    test_no_land();
    test_room();
    test_kept();
    test_between();
    return check_report();
}
