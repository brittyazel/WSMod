// square_limits.c - the numbers in the game's code (see square_limits.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "square_limits.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <windows.h>

#include <string.h>

// The two limits, compares in FUN_140381970, each followed by the jump out of its loop: 81 F9 is `cmp ecx, imm32`
static constexpr uint32_t VERTEX_COMPARE_RVA = 0x381df8;
#define VERTEX_COMPARE "81 F9 00 40 00 00 0F 87"
static constexpr uint32_t INDEX_COMPARE_RVA = 0x381e0a;
#define INDEX_COMPARE "81 F9 00 00 01 00 0F 87"
/// Where the number is in the compare.
static constexpr uint32_t COMPARE_NUMBER = 2;

// Where the job works out its tries: `mov r8d, 8000` (the most), then `shl edx, 4` on the density. The shift is made an
// `imul edx, edx, imm8` of the same length, whose number is its last byte.
static constexpr uint32_t MOST_TRIES_RVA = 0x381a65;
#define MOST_TRIES "41 B8 40 1F 00 00"
static constexpr uint32_t MOST_TRIES_NUMBER = 2;
static constexpr uint32_t GAME_MOST_TRIES = 8000;
static constexpr uint32_t TRIES_SHIFT_RVA = 0x381a83;
#define TRIES_SHIFT "C1 E2 04 8B 0C 81 41 3B D0 41 0F 47 D0"
static constexpr uint8_t TRIES_MULTIPLY[] = {0x6b, 0xd2, WSMOD_SQUARE_GAME_SIXTEENTHS};
static constexpr uint32_t TRIES_MULTIPLY_NUMBER = 2;

static constexpr uint32_t SET_AREA_RVA = 0x355d50;
#define SET_AREA_START \
        "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 41 54 41 55 41 56 41 57 48 81 EC D0 00 00 00"
static constexpr size_t SET_AREA_START_LENGTH = 31;

/// The squares of a scene that have plants, in squares: `right` and `bottom` are one past the last.
typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} SquareArea;

/// Where a scene keeps its SquareArea.
static constexpr size_t SCENE_AREA = 0x9c0;

/// How often the off switch is looked for, in milliseconds.
static constexpr uint64_t SWITCH_INTERVAL_MS = 1000;

/// FUN_140355d50: sets which squares of a scene have plants (main thread). A square that leaves the area has its job
/// stopped and waited for; one that enters it is queued to be grown. The game calls it with an empty area when its
/// density setting changes, and grows them all again in the next frame.
///
/// @param scene  The scene.
/// @param area   The new area.
/// @return Always 0.
typedef uint64_t SetArea(uint8_t* scene, const SquareArea* area);

static SetArea* g_set_area;
static WSModFileSwitch g_off_switch;

/// The numbers in the job's code.
typedef struct {
    bool raised; ///< The raised limits, else the game's.
    uint32_t sixteenths; ///< The density.
} SquareNumbers;

static const SquareNumbers GAME_NUMBERS = {.raised = false, .sixteenths = WSMOD_SQUARE_GAME_SIXTEENTHS};
static SquareNumbers g_asked; ///< What the code was last asked to have.
static SquareNumbers g_written; ///< What it has.

/// Writes bytes into the game's code.
///
/// @param rva     Where.
/// @param bytes   The bytes.
/// @param length  How many.
/// @return False if they cannot be written.
static bool write_bytes(const uint32_t rva, const void* bytes, const size_t length) {
    void* destination = wsmod_game_image_rva_to_ptr(rva, length);
    return destination != nullptr && wsmod_memory_write_code(destination, bytes, length);
}

/// Writes all four numbers.
///
/// @param numbers  The numbers.
/// @return False if one cannot be written.
static bool write_all(const SquareNumbers numbers) {
    const uint32_t vertices = numbers.raised ? WSMOD_SQUARE_RAISED_VERTICES : WSMOD_SQUARE_GAME_VERTICES;
    const uint32_t indices = numbers.raised ? WSMOD_SQUARE_RAISED_INDICES : WSMOD_SQUARE_GAME_INDICES;
    const uint32_t most_tries = GAME_MOST_TRIES * numbers.sixteenths / WSMOD_SQUARE_GAME_SIXTEENTHS;
    const uint8_t multiplier = (uint8_t)numbers.sixteenths;
    return write_bytes(VERTEX_COMPARE_RVA + COMPARE_NUMBER, &vertices, sizeof vertices) &&
        write_bytes(INDEX_COMPARE_RVA + COMPARE_NUMBER, &indices, sizeof indices) &&
        write_bytes(MOST_TRIES_RVA + MOST_TRIES_NUMBER, &most_tries, sizeof most_tries) &&
        write_bytes(TRIES_SHIFT_RVA + TRIES_MULTIPLY_NUMBER, &multiplier, sizeof multiplier);
}

/// Puts numbers into the code, or the game's own if they cannot all be written. A job of another scene may run
/// meanwhile: any mix of old and new bytes it could read is still within the raised limits, and a number of tries.
///
/// @param numbers  The numbers.
/// @return False if they could not be written.
static bool change_numbers(const SquareNumbers numbers) {
    g_asked = numbers;
    if (!write_all(numbers)) {
        (void)write_all(GAME_NUMBERS);
        g_written = GAME_NUMBERS;
        return false;
    }
    g_written = numbers;
    return true;
}

/// Works out the numbers the job should have now.
///
/// @param density_percent  The density, in percent.
/// @return The game's while the off switch is there, else the raised limits and the density, to the nearest sixteenth.
static SquareNumbers wanted_numbers(const uint32_t density_percent) {
    if (g_off_switch.on) {
        return GAME_NUMBERS;
    }
    const uint32_t sixteenths = (density_percent * WSMOD_SQUARE_GAME_SIXTEENTHS + 50) / 100;
    const SquareNumbers numbers = {.raised = true, .sixteenths = sixteenths};
    return numbers;
}

/// Tells whether a scene has squares with plants.
///
/// @param scene  The scene.
/// @return True if its area is not empty.
static bool has_squares(const uint8_t* scene) {
    SquareArea area;
    memcpy(&area, scene + SCENE_AREA, sizeof area);
    return area.left < area.right && area.top < area.bottom;
}

/// Checks the job's code and the area function, then writes the numbers before any square is grown. The multiply goes
/// in first and whole, with the game's own 16: from then on only its number changes, while jobs may run.
bool wsmod_square_limits_start(const uint32_t density_percent) {
    if (!wsmod_game_image_matches_pattern(VERTEX_COMPARE_RVA, VERTEX_COMPARE) ||
        !wsmod_game_image_matches_pattern(INDEX_COMPARE_RVA, INDEX_COMPARE) ||
        !wsmod_game_image_matches_pattern(MOST_TRIES_RVA, MOST_TRIES) ||
        !wsmod_game_image_matches_pattern(TRIES_SHIFT_RVA, TRIES_SHIFT) ||
        !wsmod_game_image_matches_pattern(SET_AREA_RVA, SET_AREA_START)) {
        wsmod_log("foliage: the plants' code is not the build this knows, nothing changed");
        return false;
    }
    g_set_area = (SetArea*)wsmod_game_image_rva_to_ptr(SET_AREA_RVA, SET_AREA_START_LENGTH);
    if (!wsmod_file_switch_init(&g_off_switch, "wsmod\\foliage_off", SWITCH_INTERVAL_MS)) {
        wsmod_log("foliage: no off switch (the path could not be made)");
    }
    (void)wsmod_file_switch_changed(&g_off_switch, GetTickCount64());
    if (!write_bytes(TRIES_SHIFT_RVA, TRIES_MULTIPLY, sizeof TRIES_MULTIPLY) ||
        !change_numbers(wanted_numbers(density_percent))) {
        wsmod_log("foliage: the plants' code cannot be written, nothing changed");
        return false;
    }
    if (g_off_switch.on) {
        wsmod_log("foliage: off for now (wsmod\\foliage_off is there): the game's own numbers");
        return true;
    }
    wsmod_log("foliage: %u%% of the game's plants; a square's may have %u vertices and %u indices (the game's limits: "
              "%u and %u)", density_percent, WSMOD_SQUARE_RAISED_VERTICES, WSMOD_SQUARE_RAISED_INDICES,
              WSMOD_SQUARE_GAME_VERTICES, WSMOD_SQUARE_GAME_INDICES);
    return true;
}

/// Empties the scene's area, which stops its jobs, and changes the numbers while none runs; the game, called next, sees
/// that the area is not what it should be and has every square grown again. A scene without plants has nothing to grow
/// again, so the change waits for one that has. Numbers that cannot be written are not tried again every frame: that
/// would grow the squares every frame.
void wsmod_square_limits_frame(uint8_t* scene, const uint64_t now_ms, const uint32_t density_percent) {
    (void)wsmod_file_switch_changed(&g_off_switch, now_ms);
    const SquareNumbers wanted = wanted_numbers(density_percent);
    const bool same = wanted.raised == g_asked.raised && wanted.sixteenths == g_asked.sixteenths;
    if (same || !has_squares(scene)) {
        return;
    }
    static const SquareArea EMPTY = {};
    (void)g_set_area(scene, &EMPTY);
    if (!change_numbers(wanted)) {
        wsmod_log("foliage: the plants' code cannot be written; the game's own numbers");
        return;
    }
    if (g_off_switch.on) {
        wsmod_log("foliage: off (wsmod\\foliage_off is there): the game's own numbers, every square is grown again");
        return;
    }
    wsmod_log("foliage: %u%% of the game's plants and the raised limits, every square is grown again", density_percent);
}

/// Returns what is in the code.
uint32_t wsmod_square_limits_sixteenths() {
    return g_written.sixteenths;
}

/// As wsmod_square_limits_sixteenths.
bool wsmod_square_limits_raised() {
    return g_written.raised;
}
