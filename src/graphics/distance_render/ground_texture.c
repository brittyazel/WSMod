// ground_texture.c - see ground_texture.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ground_texture.h"

#include <math.h>
#include <string.h>

// The file's head, in bytes: a mark and numbers of 32 bits, how each plane is packed, and each size's length.
static constexpr uint32_t MARK = 0x00474658; // "XFG", backwards
static constexpr size_t WIDTH_AT = 8;
static constexpr size_t HEIGHT_AT = 12;
static constexpr size_t SIZES_AT = 24;
static constexpr size_t FORMAT_AT = 32;
static constexpr size_t KIND_AT = 36;
static constexpr size_t PLANES_AT = 40; ///< Three bytes each: its quality, whether it is one value, and that.
static constexpr size_t LENGTHS_AT = 56;
static constexpr uint32_t PACKED_FORMAT = 1;
static constexpr uint32_t HALF_COLOR_KIND = 0; ///< The two planes of colour have half the size.
static constexpr uint32_t MOST_SIZES = 13;
static constexpr uint32_t MOST_SIDE = 4096;

static constexpr size_t PLANES = 4;
static constexpr size_t SIDE = WSMOD_GROUND_TEXTURE_SIDE;
static constexpr size_t GROUP = 16; ///< Planes come in groups of 16 x 16 pixels: 4 blocks, or 1 of a half plane.

/// JPEG's order of a block's numbers.
static constexpr uint8_t ZIGZAG[64] = {
        0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14,
        21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60,
        61, 54, 47, 55, 62, 63,
    };
/// JPEG's own tables of how coarse each number is, for brightness and for colour.
static constexpr uint8_t COARSE[2][64] = {
        {16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29,
         51, 87, 80, 62, 18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87, 103, 121,
         120, 101, 72, 92, 95, 98, 112, 100, 103, 99},
        {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99,
         99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
         99, 99, 99, 99, 99, 99, 99, 99},
    };

/// One of JPEG's own code tables: how many codes there are of each length from 1 to 16 bits, and what they mean.
typedef struct {
    uint8_t counts[16];
    uint8_t values[162];
} CodeTable;

/// For a block's first number and for the others, each for brightness and for colour.
static constexpr CodeTable FIRST_CODES[2] = {
        {{0, 1, 5, 1, 1, 1, 1, 1, 1}, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
        {{0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1}, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
    };
static constexpr CodeTable OTHER_CODES[2] = {
        {{0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125},
         {0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71,
          0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72,
          0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37,
          0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
          0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83,
          0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3,
          0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
          0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
          0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa}},
        {{0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 119},
         {0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22,
          0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1,
          0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36,
          0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58,
          0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a,
          0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a,
          0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba,
          0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
          0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa}},
    };

/// Bits being read, the highest of each byte first.
typedef struct {
    const uint8_t* bytes;
    size_t bits; ///< How many there are.
    size_t at;
    bool over; ///< More were wanted than there are, or a code that means nothing.
} Bits;

/// Reads bits as a number.
///
/// @param bits   The bits.
/// @param count  How many, up to 16.
/// @return The number; 0 past the end.
static uint32_t read_bits(Bits* bits, const uint32_t count) {
    if (count > bits->bits - bits->at) {
        bits->over = true;
        bits->at = bits->bits;
        return 0;
    }
    uint32_t value = 0;
    for (uint32_t i = 0; i < count; i++) {
        value = value << 1 | (bits->bytes[bits->at / 8] >> (7 - bits->at % 8) & 1);
        bits->at++;
    }
    return value;
}

/// Reads a code.
///
/// @param bits   The bits.
/// @param table  Its table.
/// @return What it means.
static uint32_t read_code(Bits* bits, const CodeTable* table) {
    uint32_t code = 0;
    uint32_t first = 0; // the first code of this length
    uint32_t index = 0; // and where its meaning is
    for (size_t length = 0; length < 16; length++) {
        code = code << 1 | read_bits(bits, 1);
        const uint32_t count = table->counts[length];
        if (code - first < count) {
            return table->values[index + code - first];
        }
        index += count;
        first = (first + count) << 1;
    }
    bits->over = true;
    return 0;
}

/// Reads a number as JPEG writes it.
///
/// @param bits   The bits.
/// @param count  How many it has.
/// @return The number.
static int32_t read_number(Bits* bits, const uint32_t count) {
    if (count == 0) {
        return 0;
    }
    const int32_t value = (int32_t)read_bits(bits, count);
    return value >= 1 << (count - 1) ? value : value - (1 << count) + 1;
}

/// Reads a block's numbers.
///
/// @param bits     The bits.
/// @param color    1 for a plane of colour, 0 for others.
/// @param coarse   How coarse each number is.
/// @param last     The plane's last first number; changed.
/// @param numbers  Receives them.
static void read_block(Bits* bits, const size_t color, const float coarse[64], int32_t* last, float numbers[64]) {
    memset(numbers, 0, 64 * sizeof *numbers);
    *last += read_number(bits, read_code(bits, &FIRST_CODES[color]) & 15);
    numbers[0] = (float)*last * coarse[0];
    size_t i = 1;
    while (i < 64 && !bits->over) {
        const uint32_t code = read_code(bits, &OTHER_CODES[color]);
        const uint32_t skipped = code >> 4;
        const uint32_t count = code & 15;
        if (count == 0) {
            if (skipped < 15) {
                break; // the rest are 0
            }
            i += 16;
            continue;
        }
        i += skipped;
        const int32_t number = read_number(bits, count);
        if (i < 64) {
            numbers[ZIGZAG[i]] = (float)number * coarse[ZIGZAG[i]];
        }
        i++;
    }
}

/// The waves a block is a sum of: [a wave][a place].
typedef struct {
    float height[8][8];
} Waves;

/// Turns a block's numbers into its pixels.
///
/// @param waves    The waves.
/// @param numbers  The numbers.
/// @param middle   Added to every pixel.
/// @param out      Receives them.
/// @param stride   How far one row is from the next.
static void draw_block(const Waves* waves, const float numbers[64], const float middle, float* out,
                       const size_t stride) {
    float rows[8][8];
    for (size_t v = 0; v < 8; v++) {
        for (size_t x = 0; x < 8; x++) {
            float sum = 0.0f;
            for (size_t u = 0; u < 8; u++) {
                sum += numbers[v * 8 + u] * waves->height[u][x];
            }
            rows[v][x] = sum;
        }
    }
    for (size_t y = 0; y < 8; y++) {
        for (size_t x = 0; x < 8; x++) {
            float sum = middle;
            for (size_t v = 0; v < 8; v++) {
                sum += rows[v][x] * waves->height[v][y];
            }
            out[y * stride + x] = sum;
        }
    }
}

/// How the planes are packed, and their pixels.
typedef struct {
    bool plain[PLANES]; ///< It is one value: there is nothing of it to read.
    float coarse[PLANES][64];
    float brightness[SIDE][SIDE];
    float color[2][SIDE / 2][SIDE / 2];
} Picture;

/// Reads how the planes are packed.
///
/// @param head     The file.
/// @param picture  Receives it; the pixels of a plain plane too.
static void read_planes(const uint8_t* head, Picture* picture) {
    for (size_t plane = 0; plane < PLANES; plane++) {
        const uint8_t* how = head + PLANES_AT + plane * 3;
        const float quality = how[0] == 0 ? 75.0f : (float)how[0];
        const float scale = quality >= 50.0f ? 200.0f - 2.0f * quality : 5000.0f / quality;
        const bool is_color = plane == 1 || plane == 2;
        for (size_t i = 0; i < 64; i++) {
            const float step = floorf(((float)COARSE[is_color][i] * scale + 50.0f) / 100.0f);
            picture->coarse[plane][i] = fminf(fmaxf(step, 1.0f), 255.0f);
        }
        picture->plain[plane] = how[1] != 0;
        for (size_t y = 0; y < SIDE; y++) {
            for (size_t x = 0; x < SIDE; x++) {
                if (plane == 0) {
                    picture->brightness[y][x] = how[2];
                } else if (is_color) {
                    picture->color[plane - 1][y / 2][x / 2] = how[2];
                }
            }
        }
    }
}

/// Unpacks a size of the texture.
///
/// @param bits     Its bits.
/// @param width    Its width in pixels, up to SIDE.
/// @param height   Its height.
/// @param picture  How it is packed; receives the pixels.
static void unpack(Bits* bits, const size_t width, const size_t height, Picture* picture) {
    Waves waves;
    for (size_t u = 0; u < 8; u++) {
        for (size_t x = 0; x < 8; x++) {
            const float share = u == 0 ? 0.35355339f : 0.5f;
            waves.height[u][x] = share * cosf((float)((2 * x + 1) * u) * 0.19634954f);
        }
    }
    int32_t last[PLANES] = {};
    for (size_t top = 0; top < height; top += GROUP) {
        for (size_t left = 0; left < width; left += GROUP) {
            for (size_t plane = 0; plane < PLANES; plane++) {
                const bool is_color = plane == 1 || plane == 2;
                const size_t blocks = picture->plain[plane] ? 0 : is_color ? 1 : 4;
                for (size_t block = 0; block < blocks; block++) {
                    float numbers[64];
                    read_block(bits, is_color, picture->coarse[plane], &last[plane], numbers);
                    if (plane == 0) {
                        float* out = &picture->brightness[top + block / 2 * 8][left + block % 2 * 8];
                        draw_block(&waves, numbers, 128.0f, out, SIDE);
                    } else if (is_color) {
                        draw_block(&waves, numbers, 0.0f, &picture->color[plane - 1][top / 2][left / 2], SIDE / 2);
                    }
                }
            }
            if (bits->over) {
                return;
            }
        }
    }
}

/// Makes a byte of a number.
///
/// @param value  It.
/// @return The nearest byte.
static uint8_t to_byte(const float value) {
    return (uint8_t)(fminf(fmaxf(value, 0.0f), 255.0f) + 0.5f);
}

/// Finds the largest size that fits and unpacks it; a smaller one is spread over the copy.
bool wsmod_ground_texture_read(const void* file, const size_t size, uint8_t rgb[SIDE][SIDE][3]) {
    const uint8_t* bytes = file;
    uint32_t mark;
    uint32_t width;
    uint32_t height;
    uint32_t sizes;
    uint32_t format;
    uint32_t kind;
    if (size < LENGTHS_AT) {
        return false;
    }
    memcpy(&mark, bytes, sizeof mark);
    memcpy(&width, bytes + WIDTH_AT, sizeof width);
    memcpy(&height, bytes + HEIGHT_AT, sizeof height);
    memcpy(&sizes, bytes + SIZES_AT, sizeof sizes);
    memcpy(&format, bytes + FORMAT_AT, sizeof format);
    memcpy(&kind, bytes + KIND_AT, sizeof kind);
    if (mark != MARK || format != PACKED_FORMAT || kind != HALF_COLOR_KIND || sizes == 0 || sizes > MOST_SIZES ||
        size < LENGTHS_AT + sizes * sizeof(uint32_t) || width == 0 || height == 0 || width > MOST_SIDE ||
        height > MOST_SIDE) {
        return false;
    }
    uint32_t smaller = 0;
    while (width >> smaller > SIDE || height >> smaller > SIDE) {
        smaller++;
    }
    if (smaller >= sizes || width >> smaller == 0 || height >> smaller == 0) {
        return false;
    }
    // the sizes are at the end of the file, the full one last
    size_t end = size;
    uint32_t length = 0;
    for (uint32_t i = 0; i <= smaller; i++) {
        end -= length;
        memcpy(&length, bytes + LENGTHS_AT + (sizes - 1 - i) * sizeof length, sizeof length);
        if (length > end) {
            return false;
        }
    }
    const size_t across = width >> smaller;
    const size_t down = height >> smaller;
    static Picture picture; // 200 KB: not for a stack
    read_planes(bytes, &picture);
    Bits bits = {.bytes = bytes + end - length, .bits = (size_t)length * 8};
    unpack(&bits, across, down, &picture);
    if (bits.over) {
        return false;
    }
    for (size_t y = 0; y < SIDE; y++) {
        for (size_t x = 0; x < SIDE; x++) {
            const size_t row = y * down / SIDE;
            const size_t column = x * across / SIDE;
            const float orange = picture.color[0][row / 2][column / 2];
            const float green = picture.color[1][row / 2][column / 2];
            const float rest = picture.brightness[row][column] - green / 2.0f;
            const float blue = rest - orange / 2.0f;
            rgb[y][x][0] = to_byte(blue + orange);
            rgb[y][x][1] = to_byte(green + rest);
            rgb[y][x][2] = to_byte(blue);
        }
    }
    return true;
}
