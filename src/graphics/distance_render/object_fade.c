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

/// A place in FUN_1403640d0, which lists a view's objects with how solid each is, that multiplies by a number from the
/// game's data. Other code reads those numbers too, so the lowest byte of the distance to the number is changed, and
/// another number of the game's is read.
typedef struct {
    uint32_t rva;
    const char* pattern; ///< The instruction, and what comes after it.
    size_t offset_byte; ///< Where in it that byte is.
    uint8_t games;
    uint8_t ours;
    uint32_t games_rva; ///< The number each leads to, ...
    uint32_t our_rva;
    float games_number; ///< ... and what it is.
    float our_number;
} Multiply;

static const Multiply MULTIPLIES[] = {
        // the view distance, for where an object is whole: `mulss xmm0, [...]; subss xmm0, xmm1; divss xmm3, xmm0`
        {
            .rva = 0x364187, .pattern = "F3 0F 59 05 29 5D 81 00 F3 0F 5C C1 F3 0F 5E D8", .offset_byte = 4,
            .games = 0x29, .ours = 0x31, .games_rva = 0xb79eb8, .our_rva = 0xb79ec0, .games_number = 0.95f,
            .our_number = 0.99f,
        },
        // the least size in percent, for the size at which it is whole: `mulss xmm11, [...]; movaps xmm13, xmm11`
        {
            .rva = 0x364151, .pattern = "F3 44 0F 59 1D E2 5B 81 00 45 0F 28 EB", .offset_byte = 5, .games = 0xe2,
            .ours = 0xd6, .games_rva = 0xb79d3c, .our_rva = 0xb79d30, .games_number = 0.01f,
            .our_number = 0.0078125f,
        },
        // that size, for the one at which it is gone: `mulss xmm13, [...]; subss xmm0, xmm13`
        {
            .rva = 0x364162, .pattern = "F3 44 0F 59 2D 19 5D 81 00 F3 41 0F 5C C5", .offset_byte = 5, .games = 0x19,
            .ours = 0x55, .games_rva = 0xb79e84, .our_rva = 0xb79ec0, .games_number = 0.75f, .our_number = 0.99f,
        },
    };
static constexpr size_t COUNT = sizeof MULTIPLIES / sizeof MULTIPLIES[0];

static bool g_known;
static bool g_short;

/// Checks a number of the game's.
///
/// @param rva     Where it is.
/// @param number  What it should be.
/// @return True if it is.
static bool number_is(const uint32_t rva, const float number) {
    const float* found = wsmod_game_image_rva_to_ptr(rva, sizeof *found);
    return found && *found == number;
}

/// Checks the instructions and the numbers.
bool wsmod_object_fade_install() {
    for (size_t i = 0; i < COUNT; i++) {
        const Multiply* multiply = &MULTIPLIES[i];
        if (!wsmod_game_image_matches_pattern(multiply->rva, multiply->pattern) ||
            !number_is(multiply->games_rva, multiply->games_number) ||
            !number_is(multiply->our_rva, multiply->our_number)) {
            wsmod_log("distance_render: the code that fades objects in is not the build this knows: they fade in as in "
                      "the game");
            return false;
        }
    }
    g_known = true;
    return true;
}

/// One byte each, so a thread that lists objects meanwhile reads the one or the other, and any mix of them is a fade.
void wsmod_object_fade_set(const bool short_fade) {
    if (!g_known || short_fade == g_short) {
        return;
    }
    for (size_t i = 0; i < COUNT; i++) {
        const Multiply* multiply = &MULTIPLIES[i];
        uint8_t* code = wsmod_game_image_rva_to_ptr(multiply->rva + (uint32_t)multiply->offset_byte, 1);
        const uint8_t* byte = short_fade ? &multiply->ours : &multiply->games;
        if (!code || !wsmod_memory_write_code(code, byte, sizeof *byte)) {
            wsmod_log("distance_render: could not change how objects fade in");
            g_known = false; // not tried again
            return;
        }
    }
    g_short = short_fade;
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("distance_render: objects are whole from 99%% of the view distance on, and however small they look");
    }
}

/// The last two numbers, one times the other.
float wsmod_object_fade_gone() {
    float gone = 1.0f;
    for (size_t i = 1; i < COUNT; i++) {
        gone *= g_short ? MULTIPLIES[i].our_number : MULTIPLIES[i].games_number;
    }
    return gone;
}
