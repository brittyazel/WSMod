// test_ground_layer.c - host unit tests of `distance_render`'s `ground_layer`, on stand-ins for the game's functions
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "graphics/distance_render/ground_layer.h"
#include "platform/game/game_file.h"
#include "platform/game/image.h"
#include "platform/memory.h"

#include <stdlib.h>
#include <string.h>

static bool g_known = true;
static uint8_t g_row[104]; ///< The table's only row, number 7.
static uint8_t g_file[4096];
static size_t g_file_size; ///< 0: there is no file.
static unsigned g_opened;
static unsigned g_closed;
static float g_tables[3][64]; ///< For brightness, for color, and for the fourth plane.

// what the unpacking was asked for, and does
static uint32_t g_width;
static uint32_t g_height;
static uint8_t g_first; ///< The first byte it was given.
static size_t g_length;
static float g_coarse[4][64];
static uint64_t g_status;
static unsigned g_unpacked;
static unsigned g_freed;

/// Finds the row.
static const uint8_t* find_layer(const uint32_t number) {
    return number == 7 ? g_row : nullptr;
}

/// Makes a picture whose blue is a pixel's column, green its row, and red 200, with 8 bytes after each row.
static uint64_t unpack(const float coarse[4][64], [[maybe_unused]] const void* unused, const uint8_t* begin,
                       const uint8_t* end, const int32_t width, const int32_t height, uint8_t** pixels,
                       uint32_t* stride) {
    CHECK((uintptr_t)coarse % 16 == 0);
    g_unpacked++;
    g_width = (uint32_t)width;
    g_height = (uint32_t)height;
    g_first = *begin;
    g_length = (size_t)(end - begin);
    memcpy(g_coarse, coarse, sizeof g_coarse);
    *stride = (uint32_t)width * 4 + 8;
    *pixels = malloc((size_t)*stride * (size_t)height);
    for (int32_t y = 0; y < height; y++) {
        for (int32_t x = 0; x < width; x++) {
            const uint8_t pixel[4] = {(uint8_t)x, (uint8_t)y, 200, 99};
            memcpy(*pixels + (size_t)y * *stride + (size_t)x * 4, pixel, sizeof pixel);
        }
    }
    return g_status;
}

/// Frees it.
static void free_memory(void* memory, const uint32_t unused) {
    CHECK(unused == 0);
    g_freed++;
    free(memory);
}

/// Hands out the stand-ins.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t size) {
    switch (rva) {
    case 0x24b540:
        return (void*)find_layer;
    case 0x2bdc20:
        return (void*)unpack;
    case 0x18b900:
        return (void*)free_memory;
    case 0xaed350:
        return g_tables[0];
    case 0xaed050:
        return g_tables[1];
    case 0xaed150:
        return g_tables[2];
    default:
        CHECK(false);
        return nullptr;
    }
}

/// It is the build this knows.
bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return g_known;
}

/// It is too.
bool wsmod_game_file_known() {
    return true;
}

/// The only file.
WSModGameFile wsmod_game_file_open(const uint16_t* name) {
    CHECK(name[0] == 'A' && name[1] == 'r' && name[2] == 't' && name[3] == 0);
    g_opened++;
    const WSModGameFile file = {.bytes = g_file_size > 0 ? g_file : nullptr, .size = g_file_size};
    return file;
}

/// Counts.
void wsmod_game_file_close([[maybe_unused]] const WSModGameFile* file) {
    g_closed++;
}

/// Reads this program's own memory; the name is shorter than what is asked for.
bool wsmod_memory_read(const uint64_t address, void* out, const size_t size) {
    CHECK(size > 4 * sizeof(uint16_t));
    memcpy(out, (const void*)(uintptr_t)address, 4 * sizeof(uint16_t));
    return true;
}

/// Writes the row.
///
/// @param meters  How much ground it covers.
/// @param name    Its file's name, or nullptr.
static void make_row(const float meters, const uint16_t* name) {
    static const uint8_t average[4] = {30, 20, 10, 128}; // blue, green, red
    const uint64_t name_at = (uintptr_t)name;
    memcpy(g_row + 32, &meters, sizeof meters);
    memcpy(g_row + 40, &name_at, sizeof name_at);
    memcpy(g_row + 56, average, sizeof average);
}

/// Writes a file: each size's bytes are all its number, the smallest 0.
///
/// @param width   The picture's width.
/// @param height  Its height.
/// @param sizes   How many sizes; each is 10 bytes longer than the one before.
static void make_file(const uint32_t width, const uint32_t height, const uint32_t sizes) {
    const uint32_t head[10] = {0x00474658, 3, width, height, 1, 1, sizes, 0, 1, 0};
    const uint8_t planes[16] = {75, 0, 0, 50, 0, 0, 100, 0, 0, 25, 0, 0};
    memcpy(g_file, head, sizeof head);
    memcpy(g_file + sizeof head, planes, sizeof planes);
    g_file_size = 56 + sizes * sizeof(uint32_t);
    for (uint32_t i = 0; i < sizes; i++) {
        const uint32_t length = 10 * (i + 1);
        memcpy(g_file + 56 + i * sizeof length, &length, sizeof length);
    }
    for (uint32_t i = 0; i < sizes; i++) {
        memset(g_file + g_file_size, (int)i, 10 * (i + 1));
        g_file_size += 10 * (i + 1);
    }
}

static uint8_t g_pixels[WSMOD_GROUND_LAYER_SIDE][WSMOD_GROUND_LAYER_SIDE][4];
static const uint16_t NAME[] = u"Art";

/// Whether a pixel is so.
static bool pixel_is(const uint32_t x, const uint32_t y, const uint8_t red, const uint8_t green, const uint8_t blue,
                     const uint8_t meters) {
    const uint8_t* pixel = g_pixels[y][x];
    return pixel[0] == red && pixel[1] == green && pixel[2] == blue && pixel[3] == meters;
}

/// Of a large picture the size that fits is unpacked, with its own bytes, as coarse as the planes' qualities say.
static void test_picture() {
    make_row(8.0f, NAME);
    make_file(1024, 1024, 11); // 128 pixels: the fourth from the end, number 7
    CHECK(wsmod_ground_layer_read(7, g_pixels));
    CHECK(g_width == 128 && g_height == 128 && g_first == 7 && g_length == 80);
    CHECK(pixel_is(0, 0, 200, 0, 0, 8) && pixel_is(127, 3, 200, 3, 127, 8));
    CHECK(g_coarse[0][1] == 5.5f && g_coarse[1][1] == 18.0f && g_coarse[2][1] == 1.0f && g_coarse[3][1] == 19.5f);
    CHECK(g_coarse[1][2] == 255.0f);
    CHECK(g_opened == g_closed && g_unpacked == g_freed);
}

/// A picture that is not square, or smaller than the copy, is spread over it.
static void test_spread() {
    make_file(512, 1024, 11);
    CHECK(wsmod_ground_layer_read(7, g_pixels) && g_width == 64 && g_height == 128);
    CHECK(pixel_is(127, 127, 200, 127, 63, 8) && pixel_is(64, 0, 200, 0, 32, 8));
    make_file(32, 32, 6);
    CHECK(wsmod_ground_layer_read(7, g_pixels) && g_width == 32 && g_first == 5);
    CHECK(pixel_is(127, 4, 200, 1, 31, 8));
}

/// Without a picture it is the average color; the ground it covers is still the row's, or the usual.
static void test_average() {
    make_row(300.0f, nullptr);
    CHECK(wsmod_ground_layer_read(7, g_pixels) && pixel_is(5, 5, 10, 20, 30, 32));
    make_row(8.0f, NAME);
    g_file_size = 0;
    CHECK(wsmod_ground_layer_read(7, g_pixels) && pixel_is(5, 5, 10, 20, 30, 8));
    make_file(1024, 1024, 11);
    g_status = 0x80004005;
    CHECK(wsmod_ground_layer_read(7, g_pixels) && pixel_is(5, 5, 10, 20, 30, 8));
    g_status = 0;
    CHECK(g_opened == g_closed && g_unpacked == g_freed);
    CHECK(!wsmod_ground_layer_read(8, g_pixels));
}

/// A broken file, or another kind of picture, is never handed to the game.
static void test_broken() {
    const unsigned before = g_unpacked;
    make_file(1024, 1024, 11);
    const size_t whole = g_file_size;
    for (size_t size = 1; size < 100; size += 3) {
        // cut in its head
        g_file_size = size;
        CHECK(wsmod_ground_layer_read(7, g_pixels) && pixel_is(5, 5, 10, 20, 30, 8));
    }
    g_file_size = whole;
    const uint32_t long_one = 5000;
    memcpy(g_file + 56 + 10 * sizeof long_one, &long_one, sizeof long_one); // longer than the file
    CHECK(wsmod_ground_layer_read(7, g_pixels) && pixel_is(5, 5, 10, 20, 30, 8));
    static const struct {
        size_t at;
        uint32_t number;
    } wrong[] = {{0, 1}, {8, 0}, {8, 8192}, {24, 0}, {24, 14}, {24, 2}, {32, 0}, {36, 1}};
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        make_file(1024, 1024, 11);
        memcpy(g_file + wrong[i].at, &wrong[i].number, sizeof wrong[i].number);
        CHECK(wsmod_ground_layer_read(7, g_pixels) && pixel_is(5, 5, 10, 20, 30, 8));
    }
    CHECK(g_unpacked == before);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    for (size_t i = 0; i < 64; i++) {
        g_tables[0][i] = 11.0f;
        g_tables[1][i] = 300.0f;
        g_tables[2][i] = 13.0f;
    }
    g_tables[0][0] = 16.0f;
    g_tables[1][0] = 17.0f;
    g_tables[1][1] = 18.0f;
    g_known = false;
    CHECK(!wsmod_ground_layer_known());
    g_known = true;
    CHECK(wsmod_ground_layer_known());
    test_picture();
    test_spread();
    test_average();
    test_broken();
    return check_report();
}
