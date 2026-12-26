// ground_layer.c - see ground_layer.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ground_layer.h"

#include "../../platform/game/game_file.h"
#include "../../platform/game/image.h"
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

/// FUN_1402bdc20: unpacks one size of a picture packed much as JPEG packs them (it changes nothing else).
///
/// @param coarse  How coarse each number of a block is, for the four planes, 16-byte aligned.
/// @param unused  Not read by the function.
/// @param begin   The packed size.
/// @param end     Its end.
/// @param width   Its width in pixels.
/// @param height  Its height.
/// @param pixels  Receives the pixels, blue, green, red and one more; free them.
/// @param stride  Receives how many bytes one row is from the next.
/// @return An HRESULT.
typedef uint64_t UnpackPicture(const float coarse[4][64], const void* unused, const uint8_t* begin, const uint8_t* end,
                               int32_t width, int32_t height, uint8_t** pixels, uint32_t* stride);
static constexpr uint32_t UNPACK_PICTURE_RVA = 0x2bdc20;
#define UNPACK_PICTURE_START \
    "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 41 54 41 55 41 56 41 57 48 81 EC D0 06 00 00 48 8B 05"

/// FUN_14018b900: frees memory of the game's.
///
/// @param memory  It, or nullptr.
/// @param unused  0.
typedef void FreeMemory(void* memory, uint32_t unused);
static constexpr uint32_t FREE_MEMORY_RVA = 0x18b900;
#define FREE_MEMORY_START "48 85 C9 0F 84 09 01 00 00 48 89 5C 24 18 57 48 83 EC 20 8B FA 48 8B D9 48 8D 15"

/// The game's tables of how coarse each number is, for a picture's four planes: brightness, two of colour, and one that
/// is not used here. FUN_1402affc0 makes `coarse` of them as coarse_of does.
#define PLANES 4
#define BLOCK 64
static constexpr uint32_t TABLE_RVAS[PLANES] = {0xaed350, 0xaed050, 0xaed050, 0xaed150};

/// The head of a picture's file.
typedef struct {
    uint32_t mark;
    uint32_t version;
    uint32_t width;
    uint32_t height;
    uint32_t depth;
    uint32_t sides;
    uint32_t sizes; ///< How many there are; the smallest is first in the file.
    uint32_t unknown;
    uint32_t format;
    uint32_t kind;
    uint8_t planes[PLANES][3]; ///< Each one's quality first.
    uint8_t rest[4];
    uint32_t lengths[]; ///< How many bytes each size is, the smallest first.
} PictureHead;
static_assert(offsetof(PictureHead, planes) == 40 && offsetof(PictureHead, lengths) == 56);
static constexpr uint32_t MARK = 0x00474658; // "XFG", backwards
static constexpr uint32_t PACKED_FORMAT = 1;
static constexpr uint32_t HALF_COLOR_KIND = 0; ///< The two planes of colour have half the size.
static constexpr uint32_t MOST_SIZES = 13;
static constexpr uint32_t MOST_SIDE = 4096;

static constexpr uint32_t SIDE = WSMOD_GROUND_LAYER_SIDE;

static FindLayer* g_find_layer;
static UnpackPicture* g_unpack_picture;
static FreeMemory* g_free_memory;
static const float* g_tables[PLANES];

/// Checks the functions' first bytes, and that the tables are there.
bool wsmod_ground_layer_known() {
    if (!wsmod_game_file_known() || !wsmod_game_image_matches_pattern(FIND_LAYER_RVA, FIND_LAYER_START) ||
        !wsmod_game_image_matches_pattern(UNPACK_PICTURE_RVA, UNPACK_PICTURE_START) ||
        !wsmod_game_image_matches_pattern(FREE_MEMORY_RVA, FREE_MEMORY_START)) {
        return false;
    }
    g_find_layer = wsmod_game_image_rva_to_ptr(FIND_LAYER_RVA, 1);
    g_unpack_picture = wsmod_game_image_rva_to_ptr(UNPACK_PICTURE_RVA, 1);
    g_free_memory = wsmod_game_image_rva_to_ptr(FREE_MEMORY_RVA, 1);
    for (size_t plane = 0; plane < PLANES; plane++) {
        g_tables[plane] = wsmod_game_image_rva_to_ptr(TABLE_RVAS[plane], BLOCK * sizeof(float));
        if (!g_tables[plane]) {
            return false;
        }
    }
    return true;
}

/// Works out how coarse a plane's numbers are.
///
/// @param quality  The plane's.
/// @param table    The game's table for it.
/// @param coarse   Receives them.
static void coarse_of(const uint8_t quality, const float table[BLOCK], float coarse[BLOCK]) {
    for (size_t i = 0; i < BLOCK; i++) {
        const float number = (200.0f - 2.0f * (float)quality) * 0.01f * table[i];
        coarse[i] = number < 1.0f ? 1.0f : number > 255.0f ? 255.0f : number;
    }
}

/// Finds the largest size of a picture that fits the copy, and unpacks it; a smaller one is spread over the copy.
///
/// @param file    The picture's file.
/// @param pixels  Receives the colours; the last number of each pixel stays.
/// @return False if it is no such picture, or broken.
static bool read_picture(const WSModGameFile* file, uint8_t pixels[SIDE][SIDE][4]) {
    const uint8_t* bytes = file->bytes;
    PictureHead head;
    if (file->size < sizeof head) {
        return false;
    }
    memcpy(&head, bytes, sizeof head);
    if (head.mark != MARK || head.format != PACKED_FORMAT || head.kind != HALF_COLOR_KIND || head.sizes == 0 ||
        head.sizes > MOST_SIZES || file->size < sizeof head + head.sizes * sizeof head.lengths[0] ||
        head.width == 0 || head.height == 0 || head.width > MOST_SIDE || head.height > MOST_SIDE) {
        return false;
    }
    uint32_t smaller = 0;
    while (head.width >> smaller > SIDE || head.height >> smaller > SIDE) {
        smaller++;
    }
    const uint32_t width = head.width >> smaller;
    const uint32_t height = head.height >> smaller;
    if (smaller >= head.sizes || width == 0 || height == 0) {
        return false;
    }
    // the sizes are at the end of the file, the full one last
    size_t end = file->size;
    uint32_t length = 0;
    for (uint32_t i = 0; i <= smaller; i++) {
        end -= length;
        const size_t at = sizeof head + (head.sizes - 1 - i) * sizeof length;
        memcpy(&length, bytes + at, sizeof length);
        if (length > end) {
            return false;
        }
    }
    alignas(16) float coarse[PLANES][BLOCK];
    for (size_t plane = 0; plane < PLANES; plane++) {
        coarse_of(head.planes[plane][0], g_tables[plane], coarse[plane]);
    }
    uint8_t* unpacked = nullptr;
    uint32_t stride = 0;
    const uint8_t* begin = bytes + end - length;
    const int32_t status = (int32_t)g_unpack_picture(coarse, nullptr, begin, begin + length, (int32_t)width,
                                                     (int32_t)height, &unpacked, &stride);
    const bool read = status >= 0 && unpacked;
    for (uint32_t y = 0; read && y < SIDE; y++) {
        const uint8_t* row = unpacked + (size_t)(y * height / SIDE) * stride;
        for (uint32_t x = 0; x < SIDE; x++) {
            const uint8_t* from = row + (size_t)(x * width / SIDE) * 4;
            pixels[y][x][0] = from[2];
            pixels[y][x][1] = from[1];
            pixels[y][x][2] = from[0];
        }
    }
    g_free_memory(unpacked, 0);
    return read;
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
        (void)read_picture(&file, pixels); // else it stays as it is
        wsmod_game_file_close(&file);
    }
    return true;
}
