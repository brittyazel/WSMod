// test_nebula.c - the nebulas' pictures smoothed (src/graphics/skybox/nebula.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/graphics/skybox/nebula.h"
#include "../../../src/platform/game/image.h"
#include "../../../src/platform/hook.h"
#include "../../../src/platform/log.h"
#include "../../../src/platform/memory.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef void MakeTexture(uint8_t* loader, void* job);
static MakeTexture* g_make;
typedef uint32_t Unpack(uint8_t* loader);
static Unpack* g_unpack;
static uint32_t g_unpacked_to; ///< What the loader asked for as the game unpacked its picture.
static void* g_made_with;

/// The game's.
static void real_make([[maybe_unused]] uint8_t* loader, void* job) {
    g_made_with = job;
}

/// The game's.
static uint32_t real_unpack(uint8_t* loader) {
    memcpy(&g_unpacked_to, loader + 0x5c, sizeof g_unpacked_to);
    return 77;
}

/// Hands out the stand-ins.
bool wsmod_hook_list_install(const WSModHookList* list, [[maybe_unused]] const char* owner) {
    CHECK(list->count == 2 && list->targets[0].rva == 0x2b08b0 && list->targets[1].rva == 0x2affc0);
    g_make = (MakeTexture*)list->targets[0].detour;
    g_unpack = (Unpack*)list->targets[1].detour;
    *list->targets[0].original = (void*)real_make;
    *list->targets[1].original = (void*)real_unpack;
    return true;
}

/// It is the build the hook knows.
bool wsmod_game_image_matches_pattern([[maybe_unused]] uint32_t rva, [[maybe_unused]] const char* pattern) {
    return true;
}

/// It is all there.
bool wsmod_memory_readable([[maybe_unused]] const void* start, [[maybe_unused]] size_t size) {
    return true;
}

static constexpr size_t WIDTH = 512;
static constexpr size_t HEIGHT = 256;
static constexpr size_t PITCH = WIDTH * 4 + 64; // more than the row is
static uint8_t g_file[0x70];

/// The file's bytes.
static const uint8_t* file_bytes([[maybe_unused]] void* file) {
    return g_file;
}

/// A slope of light with a bright star, in colored squares of 16 and with steps of brightness at each 8.
///
/// @param pixels  Receives it.
static void fill(uint8_t* pixels) {
    memset(pixels, 0xcd, PITCH * HEIGHT);
    for (size_t y = 0; y < HEIGHT; y++) {
        for (size_t x = 0; x < WIDTH; x++) {
            uint8_t* pixel = pixels + y * PITCH + x * 4;
            const int light = 60 + (int)(x / 8) + ((x / 8 + y / 8) % 2 == 0 ? 3 : -3);
            const int color = (x / 16 + y / 16) % 2 == 0 ? 12 : -12;
            pixel[0] = (uint8_t)(light + color);
            pixel[1] = (uint8_t)light;
            pixel[2] = (uint8_t)(light - color);
            pixel[3] = 200;
        }
    }
    memset(pixels + 100 * PITCH + 204 * 4, 250, 3);
}

/// The brightness of a pixel.
///
/// @param pixel  The pixel.
/// @return It.
static float light_of(const uint8_t* pixel) {
    return 0.25f * (float)pixel[0] + 0.5f * (float)pixel[1] + 0.25f * (float)pixel[2];
}

/// The mean step between neighbors across the squares' edges of 16, in brightness and in color.
///
/// @param pixels  The picture.
/// @param color   Whether in color.
/// @param down    Whether from row to row, not from column to column.
/// @return It.
static float steps(const uint8_t* pixels, const bool color, const bool down) {
    float sum = 0.0f;
    unsigned count = 0;
    for (size_t y = 32; y < HEIGHT - 32; y += down ? 16 : 1) {
        for (size_t x = 32; x < WIDTH - 32; x += down ? 1 : 16) {
            const uint8_t* after = pixels + y * PITCH + x * 4;
            const uint8_t* before = after - (down ? PITCH : 4);
            const float step = color
                                   ? (float)(after[0] - after[2]) - (float)(before[0] - before[2])
                                   : light_of(after) - light_of(before);
            sum += fabsf(step);
            count++;
        }
    }
    return sum / (float)count;
}

/// The squares go, the light and the star stay, and nothing beside the rows is touched.
static void test_smooth() {
    uint8_t* pixels = malloc(PITCH * HEIGHT);
    CHECK(pixels != nullptr);
    fill(pixels);
    const float light[2] = {steps(pixels, false, false), steps(pixels, false, true)};
    const float color[2] = {steps(pixels, true, false), steps(pixels, true, true)};
    CHECK(wsmod_nebula_smooth(pixels, WIDTH, HEIGHT, PITCH));
    for (int down = 0; down < 2; down++) {
        CHECK(steps(pixels, false, down == 1) < 0.2f * light[down]);
        CHECK(steps(pixels, true, down == 1) < 0.2f * color[down]);
    }
    float most = 0.0f;
    for (size_t y = 8; y < HEIGHT - 8; y++) {
        for (size_t x = 8; x < WIDTH - 8; x++) {
            const uint8_t* pixel = pixels + y * PITCH + x * 4;
            const bool star = x >= 200 && x < 210 && y >= 96 && y < 106;
            most = star ? most : fmaxf(most, fabsf(light_of(pixel) - (60.0f + (float)x / 8.0f)));
            CHECK(pixel[3] == 200);
        }
        CHECK(pixels[y * PITCH + WIDTH * 4] == 0xcd && pixels[y * PITCH + PITCH - 1] == 0xcd);
    }
    CHECK(most < 6.0f);
    CHECK(light_of(pixels + 100 * PITCH + 204 * 4) > 130.0f); // it was 250 in 85
    free(pixels);
}

/// A dim haze is out well before the sides, with no step; a bright cloud stays; the middle and the colors do too.
static void test_fade() {
    uint8_t* pixels = malloc(PITCH * HEIGHT);
    CHECK(pixels != nullptr);
    memset(pixels, 0xcd, PITCH * HEIGHT);
    for (size_t y = 0; y < HEIGHT; y++) {
        for (size_t x = 0; x < WIDTH; x++) {
            const bool cloud = x >= 380 && x < 440 && y >= 100 && y < 160;
            memset(pixels + y * PITCH + x * 4, cloud ? 180 : 40, 3);
            pixels[y * PITCH + x * 4 + 3] = 240;
        }
    }
    CHECK(wsmod_nebula_fade(pixels, WIDTH, HEIGHT, PITCH));
    const uint8_t* middle = pixels + 128 * PITCH;
    CHECK(middle[256 * 4 + 3] == 240 && middle[410 * 4 + 3] > 235); // the middle, and the cloud
    CHECK(middle[100 * 4 + 3] < 170 && middle[20 * 4 + 3] < 5 && middle[3] == 0 && middle[(WIDTH - 1) * 4 + 3] == 0);
    CHECK(pixels[256 * 4 + 3] == 0 && pixels[(HEIGHT - 1) * PITCH + 256 * 4 + 3] == 0);
    for (size_t x = 1; x < 256; x++) {
        CHECK(abs(middle[x * 4 + 3] - middle[x * 4 - 1]) <= 4);
        CHECK(middle[x * 4] == 40);
    }
    CHECK(middle[WIDTH * 4] == 0xcd);
    free(pixels);
}

/// Half the size, down to one pixel.
static void test_halve() {
    static const uint8_t from[2][16] = {
            {10, 0, 0, 4, 20, 0, 0, 4, 1, 1, 1, 1, 3, 3, 3, 3},
            {30, 0, 0, 4, 40, 0, 0, 4, 1, 1, 1, 1, 3, 3, 3, 3}
        };
    uint8_t to[8];
    wsmod_nebula_halve(from[0], 16, to, 8, 4, 2);
    CHECK(to[0] == 25 && to[3] == 4 && to[4] == 2 && to[7] == 2);
    uint8_t one[4];
    wsmod_nebula_halve(to, 8, one, 4, 2, 1);
    CHECK(one[0] == 14 && one[3] == 3);
}

/// Only the two known pictures are touched, with their smaller versions.
static void test_loader() {
    alignas(8) static uint8_t loader[0x1a8];
    static const void* functions[5];
    functions[4] = (const void*)file_bytes;
    static const void* file = functions;
    const void* address = &file;
    memcpy(loader + 0x160, &address, sizeof address);
    const uint32_t desc[5] = {512, 256, 10, 1, 87};
    memcpy(loader + 0x6c, desc, sizeof desc);
    const uint32_t header[2] = {512, 256};
    memcpy(g_file + 8, header, sizeof header);
    uint8_t* pictures[10];
    for (size_t i = 0; i < 10; i++) {
        const size_t rows = HEIGHT >> i > 0 ? HEIGHT >> i : 1;
        const uint32_t pitch = i == 0 ? (uint32_t)PITCH : (uint32_t)((WIDTH >> i) * 4);
        pictures[i] = calloc(rows, pitch);
        CHECK(pictures[i] != nullptr);
        memcpy(loader + 0x98 + i * 16, &pictures[i], sizeof pictures[i]);
        memcpy(loader + 0x98 + i * 16 + 8, &pitch, sizeof pitch);
    }
    fill(pictures[0]);
    uint8_t* before = malloc(PITCH * HEIGHT);
    CHECK(before != nullptr);
    memcpy(before, pictures[0], PITCH * HEIGHT);
    int job;
    uint32_t sizes[10] = {16, 16, 48, 48, 48, 96, 432, 1840, 7040, 27184}; // the ring's
    memcpy(g_file + 0x38, sizes, sizeof sizes);
    CHECK(g_unpack(loader) == 77 && g_unpacked_to == 0); // as the game has it
    g_make(loader, &job);
    CHECK(g_made_with == &job && memcmp(before, pictures[0], PITCH * HEIGHT) == 0);
    sizes[7] = 2144;
    sizes[8] = 5936;
    sizes[9] = 16896;
    memcpy(g_file + 0x38, sizes, sizeof sizes);
    CHECK(g_unpack(loader) == 77 && g_unpacked_to == 1); // four bytes a pixel, whatever the setting
    alignas(8) static uint8_t failed[0x1a8]; // its file could not be read
    CHECK(g_unpack(failed) == 77 && g_unpacked_to == 0);
    const uint32_t packed = 77;
    memcpy(loader + 0x7c, &packed, sizeof packed);
    g_make(loader, nullptr);
    CHECK(g_made_with == nullptr && memcmp(before, pictures[0], PITCH * HEIGHT) == 0); // in another format
    memcpy(loader + 0x7c, &desc[4], sizeof desc[4]);
    g_make(loader, nullptr);
    CHECK(memcmp(before, pictures[0], PITCH * HEIGHT) != 0);
    CHECK(near(light_of(pictures[1] + 64 * 1024 + 128 * 4), 92.0f, 6.0f));
    CHECK(pictures[0][3] == 0 && pictures[9][3] < 190 && pictures[9][3] > 60); // the colorful one fades out
    fill(pictures[0]);
    sizes[7] = 2000;
    sizes[8] = 5360;
    sizes[9] = 15344;
    memcpy(g_file + 0x38, sizes, sizeof sizes);
    g_make(loader, nullptr);
    CHECK(pictures[0][3] == 200 && pictures[9][3] == 200); // and the green one does not
    for (size_t i = 0; i < 10; i++) {
        free(pictures[i]);
    }
    free(before);
}

/// The sun's quarter disc, packed badly: with blocks and a dark rim where the four meet it becomes the same all around,
/// with no slope at the middle, and as bright as it was; what is no disc stays.
static void test_round() {
    static constexpr size_t SIDE = 256;
    static uint8_t pixels[(SIDE * 4 + 16) * SIDE];
    static constexpr size_t ROW = SIDE * 4 + 16;
    memset(pixels, 0xcd, sizeof pixels);
    for (size_t y = 0; y < SIDE; y++) {
        for (size_t x = 0; x < SIDE; x++) {
            const float far = hypotf((float)(SIDE - x), (float)(SIDE - y));
            const float light = fmaxf(0.0f, fminf(230.0f, 460.0f - 2.5f * far));
            const float block = (x / 8 + y / 8) % 2 == 0 ? 6.0f : -6.0f;
            const float rim = x > SIDE - 4 || y > SIDE - 4 ? -40.0f : 0.0f;
            for (size_t k = 0; k < 4; k++) {
                pixels[y * ROW + x * 4 + k] = (uint8_t)fmaxf(0.0f, light + block + rim);
            }
        }
    }
    float off = 0.0f;
    CHECK(wsmod_sun_round(pixels, SIDE, ROW, &off) && off > 2.0f && off < 12.0f);
    const uint8_t* last = pixels + (SIDE - 1) * ROW;
    for (size_t x = SIDE - 70; x < SIDE; x++) {
        // along the line where two quarters meet, and across to it
        CHECK(abs(last[x * 4] - last[(x - 1) * 4]) <= 2);
        CHECK(abs(last[x * 4] - pixels[(SIDE - 9) * ROW + x * 4]) <= 4);
        CHECK(abs(last[x * 4] - pixels[x * ROW + (SIDE - 1) * 4]) <= 2);
    }
    CHECK(near((float)pixels[(SIDE - 40) * ROW + (SIDE - 40) * 4], 228.0f, 5.0f) && pixels[0] < 8);
    CHECK(pixels[SIDE * 4] == 0xcd);

    for (size_t x = 0; x < SIDE * ROW; x++) {
        pixels[x] = (uint8_t)(x % ROW / 4 % 2 == 0 ? 255 : 0);
    }
    CHECK(!wsmod_sun_round(pixels, SIDE, ROW, nullptr) && pixels[0] == 255 && pixels[4] == 0);
}

int main() {
    CHECK(wsmod_nebula_install());
    test_smooth();
    test_fade();
    test_halve();
    test_round();
    test_loader();
    return check_report();
}
