// picture_file.c - see picture_file.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "picture_file.h"

#include "../../utils/bc1.h"

#include "image.h"

#include <stddef.h>
#include <string.h>

/// FUN_1402bdc20: unpacks one size of a picture packed much as JPEG packs them (it changes nothing else).
///
/// @param coarse  How coarse each number of a block is, for the four planes, 16-byte aligned.
/// @param unused  Not read by the function.
/// @param begin   The packed size.
/// @param end     Its end.
/// @param width   Its width in pixels.
/// @param height  Its height.
/// @param pixels  Receives the pixels, blue, green, red, and one more; free them.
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

/// The game's tables of how coarse each number is, for a picture's four planes: brightness, two of color, and the
/// last channel. FUN_1402affc0 makes `coarse` of them as coarse_of does.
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
    uint32_t blocks; ///< How it is packed if not as PACKED_FORMAT.
    uint32_t format;
    uint32_t kind;
    uint8_t planes[PLANES][3]; ///< Each one's quality first.
    uint8_t rest[4];
    uint32_t lengths[]; ///< How many bytes each size is, the smallest first.
} PictureHead;

static_assert(offsetof(PictureHead, planes) == 40 && offsetof(PictureHead, lengths) == 56);
static constexpr uint32_t MARK = 0x00474658; // "XFG", backward
static constexpr uint32_t PLAIN_FORMAT = 0;
static constexpr uint32_t PACKED_FORMAT = 1;
static constexpr uint32_t BC1_BLOCKS = 13;
static constexpr uint32_t BC3_BLOCKS = 15;
static constexpr uint32_t HALF_COLOR_KIND = 0; ///< The two planes of color have half the size.
static constexpr uint32_t MOST_SIZES = 13;
static constexpr uint32_t MOST_SIDE = 4096;

static UnpackPicture* g_unpack_picture;
static FreeMemory* g_free_memory;
static const float* g_tables[PLANES];

/// Checks the functions' first bytes, and that the tables are there.
bool wsmod_picture_file_known() {
    if (!wsmod_game_file_known() || !wsmod_game_image_matches_pattern(UNPACK_PICTURE_RVA, UNPACK_PICTURE_START) ||
        !wsmod_game_image_matches_pattern(FREE_MEMORY_RVA, FREE_MEMORY_START)) {
        return false;
    }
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
        coarse[i] = number;
        if (number < 1.0f) {
            coarse[i] = 1.0f;
        }
        else if (number > 255.0f) {
            coarse[i] = 255.0f;
        }
    }
}

/// Reads a size packed as PACKED_FORMAT.
///
/// @param head    The picture's head.
/// @param packed  The size's bytes.
/// @param length  How many.
/// @param width   Its width in pixels.
/// @param height  Its height.
/// @param side    The copy's.
/// @param pixels  Receives the copy.
/// @return False if the game cannot unpack it.
static bool read_packed(const PictureHead* head, const uint8_t* packed, const size_t length, const uint32_t width,
                        const uint32_t height, const uint32_t side, uint8_t* pixels) {
    alignas(16) float coarse[PLANES][BLOCK];
    for (size_t plane = 0; plane < PLANES; plane++) {
        coarse_of(head->planes[plane][0], g_tables[plane], coarse[plane]);
    }
    uint8_t* unpacked = nullptr;
    uint32_t stride = 0;
    const int32_t status = (int32_t)g_unpack_picture(coarse, nullptr, packed, packed + length, (int32_t)width,
                                                     (int32_t)height, &unpacked, &stride);
    const bool read = status >= 0 && unpacked;
    for (uint32_t y = 0; read && y < side; y++) {
        const uint8_t* row = unpacked + (size_t)(y * height / side) * stride;
        for (uint32_t x = 0; x < side; x++) {
            const uint8_t* from = row + (size_t)(x * width / side) * 4;
            uint8_t* to = pixels + ((size_t)y * side + x) * 4;
            to[0] = from[2];
            to[1] = from[1];
            to[2] = from[0];
            to[3] = from[3];
        }
    }
    g_free_memory(unpacked, 0);
    return read;
}

/// Reads a size made of BC1 or BC3 blocks.
///
/// @param blocks  Its blocks.
/// @param stride  How far one's colors are from the next's: 8 for BC1, 16 for BC3.
/// @param width   Its width in pixels.
/// @param height  Its height.
/// @param side    The copy's.
/// @param pixels  Receives the copy.
static void read_blocks(const uint8_t* blocks, const size_t stride, const uint32_t width, const uint32_t height,
                        const uint32_t side, uint8_t* pixels) {
    const bool with_alpha = stride != WSMOD_BC1_BLOCK_BYTES;
    const size_t across = (width + 3) / 4;
    size_t last = SIZE_MAX;
    uint8_t rgb[16][3];
    uint8_t alpha[16];
    memset(alpha, 255, sizeof alpha);
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x++) {
            const uint32_t from_x = x * width / side;
            const uint32_t from_y = y * height / side;
            const size_t number = from_y / 4 * across + from_x / 4;
            if (number != last) {
                const uint8_t* block = blocks + number * stride;
                if (with_alpha) {
                    wsmod_bc3_alpha(block, alpha);
                }
                wsmod_bc1_unpack(block + stride - WSMOD_BC1_BLOCK_BYTES, with_alpha, rgb);
                last = number;
            }
            const size_t pixel = from_y % 4 * 4 + from_x % 4;
            uint8_t* to = pixels + ((size_t)y * side + x) * 4;
            memcpy(to, rgb[pixel], sizeof rgb[pixel]);
            to[3] = alpha[pixel];
        }
    }
}

/// Finds the largest size that fits the copy: the sizes are at the end of the file, the full one last.
bool wsmod_picture_file_read(const WSModGameFile* file, const uint32_t side, uint8_t* pixels) {
    const uint8_t* bytes = file->bytes;
    PictureHead head;
    if (!bytes || file->size < sizeof head) {
        return false;
    }
    memcpy(&head, bytes, sizeof head);
    const bool packed = head.format == PACKED_FORMAT && head.kind == HALF_COLOR_KIND;
    const bool plain = head.format == PLAIN_FORMAT && (head.blocks == BC1_BLOCKS || head.blocks == BC3_BLOCKS);
    const bool kind_known = head.mark == MARK && (packed || plain);
    const bool sizes_there = head.sizes > 0 && head.sizes <= MOST_SIZES &&
        file->size >= sizeof head + head.sizes * sizeof head.lengths[0];
    const bool sides_right = head.width > 0 && head.height > 0 && head.width <= MOST_SIDE && head.height <= MOST_SIDE;
    if (!kind_known || !sizes_there || !sides_right) {
        return false;
    }
    uint32_t smaller = 0;
    while (head.width >> smaller > side || head.height >> smaller > side) {
        smaller++;
    }
    const uint32_t width = head.width >> smaller;
    const uint32_t height = head.height >> smaller;
    if (smaller >= head.sizes || width == 0 || height == 0) {
        return false;
    }
    const size_t stride = head.blocks == BC1_BLOCKS ? WSMOD_BC1_BLOCK_BYTES : 2 * WSMOD_BC1_BLOCK_BYTES;
    size_t end = file->size;
    size_t length = 0;
    for (uint32_t i = 0; i <= smaller; i++) {
        end -= length;
        if (packed) {
            uint32_t of_size;
            memcpy(&of_size, bytes + sizeof head + (head.sizes - 1 - i) * sizeof of_size, sizeof of_size);
            length = of_size;
        }
        else {
            const size_t across = ((head.width >> i) + 3) / 4;
            const size_t down = ((head.height >> i) + 3) / 4;
            length = across * down * stride;
        }
        if (length > end) {
            return false;
        }
    }
    const uint8_t* begin = bytes + end - length;
    if (packed) {
        return read_packed(&head, begin, length, width, height, side, pixels);
    }
    read_blocks(begin, stride, width, height, side, pixels);
    return true;
}
