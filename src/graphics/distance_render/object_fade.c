// object_fade.c - see object_fade.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_fade.h"

#include "../../platform/game/image.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// Where FUN_1403640d0, which lists a view's objects with how solid each is, multiplies the view distance by a number
/// from the game's data: `mulss xmm0, [rip + 0x815d29]; subss xmm0, xmm1; divss xmm3, xmm0`.
static constexpr uint32_t MULTIPLY_RVA = 0x364187;
#define MULTIPLY "F3 0F 59 05 29 5D 81 00 F3 0F 5C C1 F3 0F 5E D8"
/// Where in it the lowest byte of that distance to the number is, and the number's address: 0.95, with 0.99 two on.
/// Another place in the game uses the 0.95 too, so the instruction is changed and not the number.
static constexpr size_t OFFSET_BYTE = 4;
static constexpr uint8_t GAMES_OFFSET = 0x29;
static constexpr uint8_t SHORT_OFFSET = 0x31;
static constexpr uint32_t NUMBERS_RVA = 0xb79eb8;
static constexpr float NUMBERS[3] = {0.95f, 0.98f, 0.99f};

static uint8_t* g_offset; ///< That byte in the game; nullptr: not known.
static bool g_short;

/// Checks the instruction and the numbers.
bool wsmod_object_fade_install() {
    const float* numbers = wsmod_game_image_rva_to_ptr(NUMBERS_RVA, sizeof NUMBERS);
    if (!numbers || memcmp(numbers, NUMBERS, sizeof NUMBERS) != 0 ||
        !wsmod_game_image_matches_pattern(MULTIPLY_RVA, MULTIPLY)) {
        wsmod_log("distance_render: the code that fades objects in is not the build this knows: they fade in as in the "
                  "game");
        return false;
    }
    g_offset = (uint8_t*)wsmod_game_image_rva_to_ptr(MULTIPLY_RVA, 1) + OFFSET_BYTE;
    return true;
}

/// One byte, so a thread that lists objects meanwhile reads the one or the other.
void wsmod_object_fade_set(const bool short_fade) {
    if (!g_offset || short_fade == g_short) {
        return;
    }
    const uint8_t offset = short_fade ? SHORT_OFFSET : GAMES_OFFSET;
    if (!wsmod_memory_write_code(g_offset, &offset, sizeof offset)) {
        wsmod_log("distance_render: could not change how objects fade in");
        g_offset = nullptr; // not tried again
        return;
    }
    g_short = short_fade;
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("distance_render: objects are whole from 99%% of the view distance on");
    }
}
