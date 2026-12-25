// test_object_fade.c - the byte that makes objects fade in faster (src/graphics/distance_render/object_fade.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "graphics/distance_render/object_fade.h"
#include "platform/game/image.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <string.h>

static uint8_t g_code[16] = {
        0xf3, 0x0f, 0x59, 0x05, 0x29, 0x5d, 0x81, 0x00, 0xf3, 0x0f, 0x5c, 0xc1, 0xf3, 0x0f, 0x5e, 0xd8,
    };
static float g_numbers[3] = {0.95f, 0.98f, 0.9f}; ///< The last is not the game's at first.
static unsigned g_writes;

/// Hands out the stand-ins.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t size) {
    CHECK(rva == 0x364187 || rva == 0xb79eb8);
    return rva == 0x364187 ? (void*)g_code : (void*)g_numbers;
}

/// It is the build this knows.
bool wsmod_game_image_matches_pattern(const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return rva == 0x364187;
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

/// The number the instruction reads: its address is counted from the end of the instruction, 8 bytes on.
///
/// @return It.
static float number_read() {
    int32_t offset;
    memcpy(&offset, g_code + 4, sizeof offset);
    const size_t at = (size_t)(0x364187 + 8 + offset - 0xb79eb8);
    CHECK(at % sizeof(float) == 0 && at < sizeof g_numbers);
    return g_numbers[at / sizeof(float)];
}

int main() {
    uint8_t games[sizeof g_code];
    memcpy(games, g_code, sizeof games);
    CHECK(!wsmod_object_fade_install()); // another build's numbers
    wsmod_object_fade_set(true);
    CHECK(g_writes == 0);
    g_numbers[2] = 0.99f;
    CHECK(wsmod_object_fade_install() && g_writes == 0);
    CHECK(number_read() == 0.95f);
    wsmod_object_fade_set(false);
    CHECK(g_writes == 0); // it is the game's already
    wsmod_object_fade_set(true);
    wsmod_object_fade_set(true);
    CHECK(g_writes == 1 && number_read() == 0.99f);
    wsmod_object_fade_set(false);
    CHECK(g_writes == 2 && memcmp(games, g_code, sizeof games) == 0);
    return check_report();
}
