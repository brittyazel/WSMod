// test_square_limits.c - tests of `foliage`'s `square_limits` and `kept_sets`: the numbers written into the game's
// code, changed by the off switch and the density only while a scene's plants are stopped, the densities of what
// keeps the game's number, and the plants that turn more freely
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game: a copy of the job's code, a
// scene with an area of squares, and the function that sets the area.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/foliage/kept_sets.h"
#include "graphics/foliage/square_limits.h"
#include "platform/files.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <stdint.h>
#include <string.h>

static constexpr uint32_t CODE_RVA = 0x381df8;
static constexpr uint32_t SET_AREA_RVA = 0x355d50;
static constexpr size_t SCENE_AREA = 0x9c0;

/// The game's bytes from the vertex compare to the jump after the index compare.
static const uint8_t GAME_CODE[] = {
        0x81, 0xf9, 0x00, 0x40, 0x00, 0x00, 0x0f, 0x87, 0x0b, 0x03, 0x00, 0x00, 0x41, 0x8b, 0x4d, 0x68,
        0x03, 0xcf, 0x81, 0xf9, 0x00, 0x00, 0x01, 0x00, 0x0f, 0x87, 0xf9, 0x02, 0x00, 0x00,
    };
static const int32_t AREA[4] = {3, 4, 12, 13};

/// The game's bytes from the most tries to the end of what is checked after the shift.
static constexpr uint32_t TRIES_RVA = 0x381a65;
static uint8_t g_tries[43];
static const uint8_t GAME_MOST_TRIES[] = {0x41, 0xb8, 0x40, 0x1f, 0x00, 0x00};
static const uint8_t GAME_SHIFT[] = {0xc1, 0xe2, 0x04, 0x8b};
static constexpr size_t SHIFT = 30;

static uint8_t g_code[sizeof GAME_CODE];
static bool g_known;
static bool g_writable = true;
static bool g_switch_on; ///< The off switch file is there.
static unsigned g_emptied; ///< Calls of the function that sets the area.
static bool g_stopped; ///< The scene's plants are stopped: the limits may be written.
static unsigned g_writes_while_growing;
static uint8_t g_scene[0xa00];

/// Logs nothing.
void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// As g_known says.
bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return g_known;
}

/// The game's function that sets the area: it must be given an empty one, for the scene.
///
/// @param scene  The scene.
/// @param area   The new area.
/// @return 0.
static uint64_t set_area(uint8_t* scene, const int32_t* area) {
    CHECK(scene == g_scene && area[0] >= area[2] && area[1] >= area[3]);
    memcpy(scene + SCENE_AREA, area, sizeof AREA);
    g_emptied++;
    g_stopped = true;
    return 0;
}

/// The copy of the compares, and set_area.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, const size_t length) {
    if (rva == SET_AREA_RVA) {
        return (void*)set_area;
    }
    if (rva >= TRIES_RVA && rva + length <= TRIES_RVA + sizeof g_tries) {
        return g_tries + (rva - TRIES_RVA);
    }
    CHECK(rva >= CODE_RVA && rva + length <= CODE_RVA + sizeof g_code);
    return g_code + (rva - CODE_RVA);
}

/// Writes into the copy, and notes when that is while plants grow.
bool wsmod_memory_write_code(void* destination, const uint8_t* source, const size_t length) {
    if (!g_writable) {
        return false;
    }
    g_writes_while_growing += !g_stopped;
    memcpy(destination, source, length);
    return true;
}

/// Nothing to set up.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, const char* relative,
                            [[maybe_unused]] const uint64_t interval_ms) {
    CHECK(strcmp(relative, "wsmod\\foliage_off") == 0);
    return true;
}

/// Follows g_switch_on.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool changed = file_switch->on != g_switch_on;
    file_switch->on = g_switch_on;
    return changed;
}

/// Tells whether the code is the game's with only these two limits in it.
///
/// @param vertices  The vertex limit.
/// @param indices   The index limit.
/// @return True if so.
static bool code_has(const uint32_t vertices, const uint32_t indices) {
    uint8_t expected[sizeof GAME_CODE];
    memcpy(expected, GAME_CODE, sizeof expected);
    memcpy(expected + 2, &vertices, sizeof vertices);
    memcpy(expected + 20, &indices, sizeof indices);
    return memcmp(g_code, expected, sizeof expected) == 0;
}

/// Tells how many tries the code makes for a density.
///
/// @param density  The density.
/// @return The tries, by the multiply and the most that are in it; 0 if the multiply is not whole.
static uint32_t tries(const uint32_t density) {
    uint32_t most;
    memcpy(&most, g_tries + 2, sizeof most);
    CHECK(g_tries[0] == 0x41 && g_tries[1] == 0xb8 && g_tries[SHIFT + 3] == 0x8b);
    if (g_tries[SHIFT] != 0x6b || g_tries[SHIFT + 1] != 0xd2) {
        return 0;
    }
    const uint32_t wanted = density * g_tries[SHIFT + 2];
    return wanted < most ? wanted : most;
}

static uint32_t g_percent = 200; ///< The density.

/// One frame: ours, then the game sets the area to what it should be and the plants grow.
///
/// @param area  What the area should be.
static void frame(const int32_t area[4]) {
    wsmod_square_limits_frame(g_scene, 0, g_percent);
    memcpy(g_scene + SCENE_AREA, area, sizeof AREA);
    g_stopped = false;
}

static uint64_t (*g_start_square)(uint8_t* square);
static uint8_t g_sets[4][0x30]; ///< Plant sets: a road's, one it shares with the grass, the grass's own, mushrooms.
static float g_seen[4]; ///< Their densities when the game's function ran.

/// Reads or writes a set's density.
///
/// @param set  Which set.
/// @return Where it is.
static float* density(const size_t set) {
    return (float*)(g_sets[set] + 0x28);
}

/// The game's start of a square's job: notes the densities.
///
/// @param square  The square.
/// @return 7, to see it handed on.
static uint64_t game_start_square([[maybe_unused]] uint8_t* square) {
    for (size_t i = 0; i < 4; i++) {
        g_seen[i] = *density(i);
    }
    return 7;
}

/// Keeps the detour.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == 0x381300);
    g_start_square = (uint64_t (*)(uint8_t*))detour;
    *original = (void*)game_start_square;
    return true;
}

/// Starts a square of a road (twice, sharing its sets) and grass, and checks what the game's function saw.
///
/// @param road       The part of its density it must see of the road's set and of the one the grass shares.
/// @param mushrooms  The same for the grass's mushrooms, which have a cap.
/// @param job        The square's running job, or nullptr.
static void check_square(const float road, const float mushrooms, void* job) {
    alignas(8) static uint8_t square[0x400];
    static uint8_t layers[3][0x10];
    const uint32_t ids[3] = {2, 113, 113};
    // the shared set has a cap of its own (305), but the road's is lower; it comes with the grass first
    const uint32_t set_ids[4] = {175, 305, 264, 305};
    void* slots[16] = {
            g_sets[1], g_sets[2], g_sets[3], nullptr, g_sets[0], g_sets[1], nullptr, nullptr, g_sets[0],
        };
    for (size_t i = 0; i < 3; i++) {
        memcpy(layers[i] + 0x0c, &ids[i], sizeof ids[i]);
        void* layer = layers[i];
        memcpy(square + 0x38 + i * sizeof layer, &layer, sizeof layer);
    }
    for (size_t i = 0; i < 4; i++) {
        memcpy(g_sets[i] + 0x18, &set_ids[i], sizeof set_ids[i]);
    }
    memcpy(square + 0x200, slots, sizeof slots);
    memcpy(square + 0x360, &job, sizeof job);
    *density(0) = 100;
    *density(1) = 60;
    *density(2) = 250;
    *density(3) = 64;
    CHECK(g_start_square(square) == 7);
    CHECK(g_seen[0] == 100 * road && g_seen[1] == 60 * road && g_seen[2] == 250 && g_seen[3] == 64 * mushrooms);
    CHECK(*density(0) == 100 && *density(1) == 60 && *density(2) == 250 && *density(3) == 64); // put back
}

alignas(8) static uint8_t g_curl_square[0x400]; ///< A square with set 361: a curl, a pod and a curl.
alignas(8) static uint8_t g_curl_set[0x60];
alignas(8) static uint8_t g_curl_plants[3][0x58];
static const float GAME_TURNS[3][2] = {{-2.705f, -2.705f}, {0.0f, 0.0f}, {-0.838f, 0.925f}};

/// Fills the square with the curls, with the game's angles.
static void make_curls() {
    const uint32_t set_id = 361;
    const uint32_t count = 3;
    memcpy(g_curl_set + 0x18, &set_id, sizeof set_id);
    memcpy(g_curl_set + 0x2c, &count, sizeof count);
    for (size_t i = 0; i < count; i++) {
        void* plant = g_curl_plants[i];
        memcpy(g_curl_set + 0x30 + i * sizeof plant, &plant, sizeof plant);
        memcpy(g_curl_plants[i] + 0x30, GAME_TURNS[i], sizeof GAME_TURNS[i]);
    }
    void* set = g_curl_set;
    memcpy(g_curl_square + 0x200 + 5 * sizeof set, &set, sizeof set);
}

/// Starts the square with the curls, and checks which way they face afterwards.
///
/// @param any  The curls must face any direction and the pod turn a little, else as in the game.
/// @param job  The square's running job, or nullptr.
static void check_turns(const bool any, void* job) {
    memcpy(g_curl_square + 0x360, &job, sizeof job);
    CHECK(g_start_square(g_curl_square) == 7);
    for (size_t i = 0; i < 3; i++) {
        float turn[2];
        memcpy(turn, g_curl_plants[i] + 0x30, sizeof turn);
        if (any && i != 1) {
            CHECK(turn[0] == 0.0f && turn[1] > 6.28f && turn[1] < 6.29f);
        }
        else if (any) {
            CHECK(turn[0] < -0.17f && turn[0] > -0.18f && turn[1] > 0.17f && turn[1] < 0.18f); // the pod: a little
        }
        else {
            CHECK(turn[0] == GAME_TURNS[i][0] && turn[1] == GAME_TURNS[i][1]);
        }
    }
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static const int32_t NONE[4] = {};
    memcpy(g_code, GAME_CODE, sizeof g_code);
    memcpy(g_tries, GAME_MOST_TRIES, sizeof GAME_MOST_TRIES);
    memcpy(g_tries + SHIFT, GAME_SHIFT, sizeof GAME_SHIFT);
    g_stopped = true; // nothing grows before the game starts

    CHECK(!wsmod_square_limits_start(200) && code_has(0x4000, 0x10000)); // another build: left alone
    CHECK(!wsmod_kept_sets_start() && g_start_square == nullptr);
    g_known = true;
    g_writable = false;
    CHECK(!wsmod_square_limits_start(200) && code_has(0x4000, 0x10000));
    g_writable = true;
    CHECK(wsmod_square_limits_start(200) && code_has(0xffff, 0x60000));
    CHECK(tries(250) == 8000 && tries(600) == 16000);
    CHECK(wsmod_kept_sets_start());
    check_square(0.5f, 29.0f / 32.0f, nullptr);
    check_square(1, 1, g_scene); // its job runs: nothing is read
    make_curls();
    check_turns(false, g_scene);
    check_turns(true, nullptr);

    frame(NONE);
    frame(AREA);
    frame(AREA);
    CHECK(g_emptied == 0); // nothing changed: the plants are left to grow

    g_switch_on = true;
    frame(AREA);
    CHECK(g_emptied == 1 && code_has(0x4000, 0x10000));
    CHECK(tries(250) == 4000 && tries(600) == 8000); // as the game's
    check_square(1, 1, nullptr);
    check_turns(false, nullptr);
    frame(AREA);
    CHECK(g_emptied == 1); // once

    frame(NONE);
    g_switch_on = false;
    frame(AREA); // the scene had no plants: the change waits
    CHECK(g_emptied == 1 && code_has(0x4000, 0x10000));
    frame(AREA);
    CHECK(g_emptied == 2 && code_has(0xffff, 0x60000));

    g_percent = 400;
    frame(AREA);
    CHECK(g_emptied == 3 && tries(250) == 16000 && tries(600) == 32000);
    check_square(0.25f, 29.0f / 64.0f, nullptr);
    g_percent = 100;
    frame(AREA);
    check_square(1, 1, nullptr);
    check_turns(true, nullptr); // at the game's density too
    g_percent = 700;
    frame(AREA);
    CHECK(g_emptied == 5 && tries(250) == 28000 && tries(600) == 56000);

    g_switch_on = true;
    g_writable = false;
    frame(AREA);
    frame(AREA);
    CHECK(g_emptied == 6); // it could not be written: not tried again every frame
    CHECK(g_writes_while_growing == 0);
    return check_report();
}
