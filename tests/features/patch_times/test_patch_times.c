// test_patch_times.c - what patch_times changes in the game's code, and that it leaves other code alone
// (src/features/patch_times/patch_times.c), on a stand-in for the few bytes it looks at
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"

#include "features/patch_times/patch_times.h"
#include "platform/game/image.h"
#include "platform/memory.h"

#include <stdint.h>
#include <string.h>

static constexpr uint32_t CODE_RVA = 0x1ba32d;

/// The game's own bytes there: a comparison with two seconds, a jump if it is no more, and the error.
static constexpr uint8_t GAME_CODE[] = {0x48, 0x3d, 0x00, 0x2d, 0x31, 0x01, 0x76, 0x0a, 0xb8, 0x07, 0x00, 0x03, 0xa0};

static uint8_t g_code[sizeof GAME_CODE];
static bool g_can_write;

/// Stands in for platform/game/image's: compares with g_code.
bool wsmod_game_image_matches(const uint32_t rva, const void* bytes, const size_t size) {
    return rva == CODE_RVA && size <= sizeof g_code && memcmp(g_code, bytes, size) == 0;
}

/// Stands in for platform/game/image's: g_code is all there is.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, const size_t length) {
    return rva == CODE_RVA && length <= sizeof g_code ? g_code : nullptr;
}

/// Stands in for platform/memory's.
bool wsmod_memory_write_code(void* destination, const uint8_t* source, const size_t length) {
    if (!g_can_write) {
        return false;
    }
    memcpy(destination, source, length);
    return true;
}

/// Puts the game's code back and runs the feature.
///
/// @param first      The code's first byte: another than the game's makes it another build.
/// @param can_write  Whether the code can be written to.
static void run(const uint8_t first, const bool can_write) {
    memcpy(g_code, GAME_CODE, sizeof g_code);
    g_code[0] = first;
    g_can_write = can_write;
    stand_in_log_clear();
    wsmod_patch_times_feature.apply(nullptr);
}

/// The jump is taken always, to where it went before, and nothing else changes.
static void test_jump() {
    run(GAME_CODE[0], true);
    CHECK(g_code[6] == 0xeb);
    CHECK(memcmp(g_code, GAME_CODE, 6) == 0);
    CHECK(memcmp(g_code + 7, GAME_CODE + 7, sizeof GAME_CODE - 7) == 0);
    CHECK(strstr(stand_in_log_last(), "any date") != nullptr);
}

/// Another build, or code that cannot be written to, stays as it is, and the log says so.
static void test_left_alone() {
    run(0x90, true);
    CHECK(g_code[0] == 0x90);
    CHECK(memcmp(g_code + 1, GAME_CODE + 1, sizeof GAME_CODE - 1) == 0);
    CHECK(strstr(stand_in_log_last(), "not the build this knows") != nullptr);

    run(GAME_CODE[0], false);
    CHECK(memcmp(g_code, GAME_CODE, sizeof GAME_CODE) == 0);
    CHECK(strstr(stand_in_log_last(), "could not write") != nullptr);
}

/// Runs the tests.
///
/// @return 0 if all passed.
int main() {
    test_jump();
    test_left_alone();
    return check_report();
}
