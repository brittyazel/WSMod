// test_ring_shape.c - the inner ring made whole (src/graphics/skybox/ring_shape.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/graphics/skybox/ring_shape.h"
#include "../../../src/platform/game/image.h"
#include "../../../src/platform/hook.h"
#include "../../../src/platform/log.h"
#include "../../../src/platform/memory.h"

#include <math.h>
#include <string.h>

typedef void BuildModel(uint8_t* resource);
static BuildModel* g_build;
static unsigned g_built;

/// The game's.
static void real_build([[maybe_unused]] uint8_t* resource) {
    g_built++;
}

/// Hands out the stand-in.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == 0x30dbb0);
    g_build = (BuildModel*)detour;
    *original = (void*)real_build;
    return true;
}

/// It is the build the hook knows.
bool wsmod_game_image_matches_pattern([[maybe_unused]] uint32_t rva, [[maybe_unused]] const char* pattern) {
    return true;
}

/// Says nothing.
void wsmod_log([[maybe_unused]] const char* format, ...) {}

/// Reads this program's own memory, but for the first page.
bool wsmod_memory_read(const uint64_t address, void* buffer, const size_t size) {
    if (address < 0x1000) {
        return false;
    }
    memcpy(buffer, (const void*)(uintptr_t)address, size);
    return true;
}

/// It is all there.
bool wsmod_memory_readable([[maybe_unused]] const void* start, [[maybe_unused]] size_t size) {
    return true;
}

enum { COLUMNS = 97, ROWS = 3, POINTS = COLUMNS * ROWS };

alignas(8) static uint8_t g_points[POINTS][24];
alignas(8) static uint8_t g_geometry[0x100];
alignas(8) static uint8_t g_data[0x300];
alignas(8) static uint8_t g_resource[0x100];
alignas(64) static uint16_t g_name[64]; ///< Names are read in whole pieces of 64 bytes.

/// A lopsided band, painted on one half, as the game's is.
static void fill() {
    static const uint16_t ACROSS[ROWS] = {0x3800, 0x3a00, 0x3c00}; // 0.5, 0.75, and 1
    const float* axis = WSMOD_INNER_RING_AXIS;
    for (int i = 0; i < POINTS; i++) {
        const float way = 6.2831853f * (float)(i / ROWS) / (float)(COLUMNS - 1);
        const float off = (float)(i % ROWS - 1) * (130.0f - 100.0f * cosf(way));
        const float level[3] = {sinf(way), 0.0f, -cosf(way)}; // nearly across the axis
        int16_t place[3];
        for (int k = 0; k < 3; k++) {
            place[k] = (int16_t)(1850.0f * level[k] + off * axis[k]);
        }
        memset(g_points[i], 0x7f, sizeof g_points[i]);
        memcpy(g_points[i], place, sizeof place);
        g_points[i][15] = cosf(way) > 0.0f ? 255 : 0;
        memcpy(g_points[i] + 22, &ACROSS[i % ROWS], sizeof ACROSS[0]);
    }
}

/// Writes a pointer.
///
/// @param at  Where.
/// @param to  To what.
static void point(uint8_t* at, const void* to) {
    memcpy(at, &to, sizeof to);
}

/// Names the resource.
///
/// @param name  Its file's name.
static void call_it(const char* name) {
    memset(g_name, 0, sizeof g_name);
    for (size_t i = 0; name[i]; i++) {
        g_name[i] = (uint16_t)name[i];
    }
}

int main() {
    const uint32_t count = POINTS;
    const uint16_t bytes = 24;
    point(g_resource + 0x18, g_name);
    point(g_resource + 0x38, g_data);
    point(g_data + 0x258, g_geometry);
    memcpy(g_geometry + 0x18, &count, sizeof count);
    memcpy(g_geometry + 0x1c, &bytes, sizeof bytes);
    point(g_geometry + 0x40, g_points);
    CHECK(wsmod_ring_shape_install());

    static uint8_t before[POINTS][24];
    fill();
    memcpy(before, g_points, sizeof before);
    call_it("Art\\Sky\\Sky_Algoroc_Ring_000.m3");
    g_build(g_resource);
    CHECK(g_built == 1 && memcmp(before, g_points, sizeof before) == 0); // another model
    call_it("Art\\Sky\\Sky_Algoroc_Ring_001.m3");
    const uint16_t other = 20;
    memcpy(g_geometry + 0x1c, &other, sizeof other);
    g_build(g_resource);
    CHECK(g_built == 2 && memcmp(before, g_points, sizeof before) == 0); // not as it is known
    memcpy(g_geometry + 0x1c, &bytes, sizeof bytes);
    g_build(g_resource);
    CHECK(g_built == 3);

    const float* axis = WSMOD_INNER_RING_AXIS;
    for (int i = 0; i < POINTS; i++) {
        int16_t now[3];
        int16_t was[3];
        memcpy(now, g_points[i], sizeof now);
        memcpy(was, before[i], sizeof was);
        const float length = sqrtf((float)now[0] * now[0] + (float)now[1] * now[1] + (float)now[2] * now[2]);
        const float off = ((float)now[0] * axis[0] + (float)now[1] * axis[1] + (float)now[2] * axis[2]) / length;
        const float wanted = (float)(i % ROWS - 1) * WSMOD_INNER_RING_DEGREES / 2.0f; // on the side it was
        CHECK(near(asinf(off) * 57.29578f, wanted, 0.1f));
        CHECK(near(atan2f(now[0], -now[2]), atan2f(was[0], -was[2]), 0.02f) || fabsf((float)was[0]) < 60.0f);
        CHECK(g_points[i][15] == 255);
        CHECK(memcmp(g_points[i] + 6, before[i] + 6, 9) == 0 && memcmp(g_points[i] + 16, before[i] + 16, 8) == 0);
    }

    // the other rings' pictures slide by one movement with two keys: once the data is there the second is the first
    alignas(8) static uint8_t model[0x100];
    alignas(8) static uint8_t movement[0x80];
    static float keys[2][2] = {{0.0f, 0.0f}, {0.0f, -1.0f}};
    static const float strange[2] = {0.5f, -1.0f};
    const uint64_t one = 1;
    const uint64_t two = 2;
    const void* data = g_data;
    const void* movements = movement;
    const void* values = keys;
    CHECK(!wsmod_ring_stop_picture((uint64_t)(uintptr_t)model));
    memcpy(model + 0x40, &data, sizeof data);
    memcpy(g_data + 0x1e0, &one, sizeof one);
    memcpy(g_data + 0x1e8, &movements, sizeof movements);
    memcpy(movement + 0x58, &two, sizeof two);
    memcpy(movement + 0x68, &values, sizeof values);
    CHECK(wsmod_ring_stop_picture((uint64_t)(uintptr_t)model) && keys[1][0] == 0.0f && keys[1][1] == 0.0f);
    memcpy(keys[1], strange, sizeof strange);
    CHECK(wsmod_ring_stop_picture((uint64_t)(uintptr_t)model) && keys[1][0] == 0.5f); // not as it is known
    return check_report();
}
