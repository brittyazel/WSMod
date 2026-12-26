// ground_layer.c - see ground_layer.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ground_layer.h"

#include "../../platform/game/game_file.h"
#include "../../platform/game/image.h"
#include "../../platform/game/picture_file.h"
#include "../../platform/memory.h"

#include <stddef.h>
#include <string.h>

/// FUN_14024b540: finds a row of the table WorldLayer, which it only reads once that is loaded.
///
/// @param number  The row's number.
/// @return It, or nullptr.
typedef const uint8_t* FindLayer(uint32_t number);
static constexpr uint32_t FIND_LAYER_RVA = 0x24b540;
#define FIND_LAYER_START \
    "40 53 48 83 EC 20 48 8B 05 F3 82 A1 00 8B D9 48 85 C0 74 18 4C 8B 05 FD 82 A1 00 8B D1 48 8D 0D"

/// What a row has where, in bytes.
static constexpr size_t ROW_METRES = 32;
static constexpr size_t ROW_COLOR_FILE = 40; ///< Its file's name, a pointer.
static constexpr size_t ROW_AVERAGE = 56; ///< Blue, green, red and one more.
static constexpr size_t MOST_NAME = 260;
/// How much a texture covers that does not say it, in metres.
static constexpr float USUAL_METRES = 32.0f;

static constexpr uint32_t SIDE = WSMOD_GROUND_LAYER_SIDE;

static FindLayer* g_find_layer;

/// Checks the function's first bytes, and what reads pictures.
bool wsmod_ground_layer_known() {
    if (!wsmod_picture_file_known() || !wsmod_game_image_matches_pattern(FIND_LAYER_RVA, FIND_LAYER_START)) {
        return false;
    }
    g_find_layer = wsmod_game_image_rva_to_ptr(FIND_LAYER_RVA, 1);
    return true;
}

/// The row's average colour everywhere, then the picture over it if there is one.
bool wsmod_ground_layer_read(const uint32_t number, uint8_t pixels[SIDE][SIDE][4]) {
    const uint8_t* row = g_find_layer(number);
    if (!row) {
        return false;
    }
    float metres;
    memcpy(&metres, row + ROW_METRES, sizeof metres);
    if (!(metres >= 1.0f && metres <= 255.0f)) {
        metres = USUAL_METRES;
    }
    const uint8_t* average = row + ROW_AVERAGE;
    const uint8_t plain[4] = {average[2], average[1], average[0], (uint8_t)(metres + 0.5f)};
    for (size_t i = 0; i < (size_t)SIDE * SIDE; i++) {
        memcpy(pixels[i / SIDE][i % SIDE], plain, sizeof plain);
    }
    uint64_t name_at;
    uint16_t name[MOST_NAME] = {};
    memcpy(&name_at, row + ROW_COLOR_FILE, sizeof name_at);
    if (name_at != 0 && wsmod_memory_read(name_at, name, sizeof name - sizeof name[0]) && name[0] != 0) {
        const WSModGameFile file = wsmod_game_file_open(name);
        const bool read = wsmod_picture_file_read(&file, SIDE, pixels[0][0]); // else it stays as it is
        wsmod_game_file_close(&file);
        for (size_t i = 0; read && i < (size_t)SIDE * SIDE; i++) {
            pixels[i / SIDE][i % SIDE][3] = plain[3];
        }
    }
    return true;
}
