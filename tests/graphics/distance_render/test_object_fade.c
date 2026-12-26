// test_object_fade.c - the bytes that make objects fade in faster (src/graphics/distance_render/object_fade.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "graphics/distance_render/object_fade.h"
#include "platform/game/image.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <string.h>

/// The three instructions as the game has them (8 or 9 bytes, then what follows), and where they are.
#define CODE_START 0x364151
#define SIZE_WHOLE 0x364151
#define SIZE_GONE 0x364162
#define FAR_WHOLE 0x364187
static uint8_t g_code[0x50];
static const uint8_t SIZE_WHOLE_CODE[] = {0xf3, 0x44, 0x0f, 0x59, 0x1d, 0xe2, 0x5b, 0x81, 0x00};
static const uint8_t SIZE_GONE_CODE[] = {0xf3, 0x44, 0x0f, 0x59, 0x2d, 0x19, 0x5d, 0x81, 0x00};
static const uint8_t FAR_WHOLE_CODE[] = {0xf3, 0x0f, 0x59, 0x05, 0x29, 0x5d, 0x81, 0x00};

/// The game's numbers from there on.
#define NUMBERS_START 0xb79d30
static float g_numbers[(0xb79ec4 - NUMBERS_START) / sizeof(float)];
static unsigned g_writes;

/// Finds a number.
///
/// @param rva  Where the game has it.
/// @return It.
static float* number_at(const uint32_t rva) {
    CHECK(rva >= NUMBERS_START && rva < NUMBERS_START + sizeof g_numbers && rva % sizeof(float) == 0);
    return &g_numbers[(rva - NUMBERS_START) / sizeof(float)];
}

/// Hands out the stand-ins.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t size) {
    if (rva >= CODE_START && rva < CODE_START + sizeof g_code) {
        return g_code + (rva - CODE_START);
    }
    return number_at(rva);
}

/// It is the build this knows.
bool wsmod_game_image_matches_pattern(const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return rva == SIZE_WHOLE || rva == SIZE_GONE || rva == FAR_WHOLE;
}

/// Writes it.
bool wsmod_memory_write_code(void* destination, const uint8_t* source, const size_t length) {
    g_writes++;
    memcpy(destination, source, length);
    return true;
}

/// Says nothing.
void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// The number an instruction reads: its address is counted from the end of the instruction, which it is the last of.
///
/// @param rva     The instruction.
/// @param length  How long it is.
/// @return It.
static float number_read(const uint32_t rva, const uint32_t length) {
    int32_t offset;
    memcpy(&offset, g_code + (rva - CODE_START) + length - sizeof offset, sizeof offset);
    return *number_at((uint32_t)((int64_t)rva + length + offset));
}

int main() {
    memcpy(g_code + (SIZE_WHOLE - CODE_START), SIZE_WHOLE_CODE, sizeof SIZE_WHOLE_CODE);
    memcpy(g_code + (SIZE_GONE - CODE_START), SIZE_GONE_CODE, sizeof SIZE_GONE_CODE);
    memcpy(g_code + (FAR_WHOLE - CODE_START), FAR_WHOLE_CODE, sizeof FAR_WHOLE_CODE);
    *number_at(0xb79d30) = 0.0078125f;
    *number_at(0xb79d3c) = 0.01f;
    *number_at(0xb79e84) = 0.75f;
    *number_at(0xb79eb8) = 0.95f;
    *number_at(0xb79ec0) = 0.9f; // not the game's at first
    uint8_t games[sizeof g_code];
    memcpy(games, g_code, sizeof games);
    CHECK(!wsmod_object_fade_install()); // another build's numbers
    wsmod_object_fade_set(true);
    CHECK(g_writes == 0);
    *number_at(0xb79ec0) = 0.99f;
    CHECK(wsmod_object_fade_install() && g_writes == 0);
    CHECK(number_read(FAR_WHOLE, 8) == 0.95f && number_read(SIZE_WHOLE, 9) == 0.01f);
    CHECK(number_read(SIZE_GONE, 9) == 0.75f);
    const float games_gone = number_read(SIZE_WHOLE, 9) * number_read(SIZE_GONE, 9);
    wsmod_object_fade_set(false);
    CHECK(g_writes == 0); // it is the game's already
    CHECK(wsmod_object_fade_gone() == games_gone);
    wsmod_object_fade_set(true);
    wsmod_object_fade_set(true);
    CHECK(g_writes == 3 && number_read(FAR_WHOLE, 8) == 0.99f);
    // things go at nearly the size they go at in the game, and are whole just above it
    const float whole = number_read(SIZE_WHOLE, 9);
    const float gone = whole * number_read(SIZE_GONE, 9);
    CHECK(gone >= games_gone && gone < games_gone * 1.04f);
    CHECK(whole > gone && whole < gone * 1.02f);
    CHECK(wsmod_object_fade_gone() == gone);
    wsmod_object_fade_set(false);
    CHECK(g_writes == 6 && memcmp(games, g_code, sizeof games) == 0);
    return check_report();
}
