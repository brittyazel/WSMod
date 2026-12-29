// test_sky_seams.c - what sky_seams changes as it is loaded, and what not (src/fixes/sky_seams/sky_seams.c, with
// src/platform/game/model_points.c), on stand-ins for the game's functions
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "fixes/sky_seams/box_edges.h"
#include "fixes/sky_seams/sky_pictures.h"
#include "fixes/sky_seams/sky_seams.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <string.h>

typedef void BuildModel(uint8_t* resource);
typedef uint32_t MakePlainTexture(uint8_t* loader, void* job);

enum { SIDE = WSMOD_BOX_SIDE, OTHER_BYTES = 64, POINTS = 3993 };

static uint8_t g_file[OTHER_BYTES + SIDE * SIDE * 4];
static BuildModel* g_build;
static MakePlainTexture* g_make;
static bool g_known_code; ///< Whether the game is the build the hooks know.
static bool g_hooks_work;
static unsigned g_built;
static unsigned g_made;
static void* g_job;
static uint8_t g_taken; ///< A byte of the first row as the game made the texture.
static bool g_is_picture; ///< Whether the file is one of the sky's.

/// The game's.
static void real_build([[maybe_unused]] uint8_t* resource) {
    g_built++;
}

/// The game's: looks at the file.
static uint32_t real_make([[maybe_unused]] uint8_t* loader, void* job) {
    g_made++;
    g_job = job;
    g_taken = g_file[OTHER_BYTES + 200 * 4];
    return 0x80004005;
}

/// Hands out the stand-ins.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    if (!g_hooks_work) {
        return false;
    }
    if (rva == 0x30dbb0) {
        g_build = (BuildModel*)detour;
        *original = (void*)real_build;
        return true;
    }
    CHECK(rva == 0x2af660);
    g_make = (MakePlainTexture*)detour;
    *original = (void*)real_make;
    return true;
}

/// As the test says.
bool wsmod_game_image_matches_pattern([[maybe_unused]] uint32_t rva, [[maybe_unused]] const char* pattern) {
    return g_known_code;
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

/// Stands in for the list of pictures, whose files are the game's.
uint8_t* wsmod_sky_picture(uint8_t* file, const uint64_t size) {
    CHECK(file == g_file && size == sizeof g_file);
    return g_is_picture ? file + OTHER_BYTES : nullptr;
}

/// Gives the file's size, as the game's object does.
static uint64_t size_of([[maybe_unused]] void* file) {
    return sizeof g_file;
}

/// Gives its bytes.
static uint8_t* bytes_of([[maybe_unused]] void* file) {
    return g_file;
}

alignas(8) static uint8_t g_points[POINTS][WSMOD_BOX_POINT_BYTES];
alignas(8) static uint8_t g_geometry[0x100];
alignas(8) static uint8_t g_data[0x300];
alignas(8) static uint8_t g_resource[0x100];
alignas(64) static uint16_t g_name[128]; ///< Names are read in whole pieces of 64 bytes.

/// Loads a model whose points are all 1 pixel from a picture's start.
///
/// @param name   Its file's name.
/// @param count  How many points it says it has.
/// @param size   How many bytes it says one has.
/// @return Whether the points were changed.
static bool changes(const char* name, const uint32_t count, const uint16_t size) {
    static const uint16_t PLACE[2] = {0x1800, 0x3000};
    memset(g_name, 0, sizeof g_name);
    for (size_t i = 0; name[i]; i++) {
        g_name[i] = (uint16_t)name[i];
    }
    memset(g_points, 0, sizeof g_points);
    for (size_t i = 0; i < POINTS; i++) {
        memcpy(g_points[i] + 12, PLACE, sizeof PLACE);
    }
    memcpy(g_geometry + 0x18, &count, sizeof count);
    memcpy(g_geometry + 0x1c, &size, sizeof size);
    const unsigned built = g_built;
    g_build(g_resource);
    CHECK(g_built == built + 1);
    uint16_t first;
    uint16_t last;
    memcpy(&first, g_points[0] + 12, sizeof first);
    memcpy(&last, g_points[count - 1] + 12, sizeof last);
    CHECK((first == 0x1400) == (last == 0x1400));
    return first == 0x1400;
}

/// Writes a pointer.
///
/// @param at  Where.
/// @param to  To what.
static void point(uint8_t* at, const void* to) {
    memcpy(at, &to, sizeof to);
}

/// The three boxes are changed, and no other model.
static void test_models() {
    point(g_resource + 0x18, g_name);
    point(g_resource + 0x38, g_data);
    point(g_data + 0x258, g_geometry);
    point(g_geometry + 0x40, g_points);
    CHECK(changes("Art\\Sky\\SkyBox\\EverstarGrove\\Sky_Skybox_EverstarGrove_Main_000.m3", POINTS, 16));
    CHECK(changes("Art\\Sky\\SkyBox\\EverstarGrove\\Sky_Skybox_EverstarGrove_FireArea_000.m3", 2608, 16));
    CHECK(changes("Art\\Sky\\SkyBox\\CryoplexArena\\Sky_Skybox_Cryoplex_000.m3", 1304, 16));
    CHECK(!changes("Art\\Sky\\SkyBox\\Winterfest\\Sky_Skybox_Winterfest_Supermall_000.m3", 1304, 16));
    CHECK(!changes("Art\\Sky\\SkyBox\\EverstarGrove\\Sky_Skybox_EverstarGrove_Main_000.m3", 3992, 16));
    CHECK(!changes("Art\\Sky\\SkyBox\\EverstarGrove\\Sky_Skybox_EverstarGrove_Main_000.m3", 2608, 24));
    CHECK(!changes("Art\\Sky\\SkyBox\\EverstarGrove\\Sky_EverstarGrove_Fire_000.m3", POINTS, 16));
    point(g_geometry + 0x40, nullptr); // not to be read
    g_build(g_resource);
}

/// A picture of the sky's is mended before the game makes a texture of it, and no other file is touched.
static void test_pictures() {
    static void* functions[5] = {[2] = (void*)size_of, [4] = (void*)bytes_of};
    static void* file[1] = {(void*)functions};
    alignas(8) static uint8_t loader[0x1a8];
    static uint8_t before[sizeof g_file];
    int job = 0;
    memset(g_file, 100, sizeof g_file);
    memset(g_file + OTHER_BYTES, 110, SIDE * 4); // the first row is off
    memcpy(before, g_file, sizeof before);
    CHECK(g_make(loader, &job) == 0x80004005 && g_made == 1 && g_job == &job); // it has no file
    point(loader + 0x160, file);
    CHECK(g_make(loader, &job) == 0x80004005 && g_made == 2 && g_taken == 110);
    CHECK(memcmp(before, g_file, sizeof before) == 0);
    g_is_picture = true;
    CHECK(g_make(loader, &job) == 0x80004005 && g_made == 3 && g_taken == 100);
    const uint8_t* pixel = g_file + OTHER_BYTES + 200 * 4;
    CHECK(pixel[0] == 100 && pixel[1] == 100 && pixel[2] == 100 && pixel[3] == 110);
    CHECK(memcmp(before, g_file, OTHER_BYTES) == 0);
}

int main() {
    // on another build, or where hooking fails, nothing is hooked
    wsmod_sky_seams_feature.apply(nullptr);
    CHECK(!g_make && !g_build);
    g_known_code = true;
    wsmod_sky_seams_feature.apply(nullptr);
    CHECK(!g_make && !g_build);
    g_hooks_work = true;
    wsmod_sky_seams_feature.apply(nullptr);
    CHECK(g_make && g_build);
    test_models();
    test_pictures();
    return check_report();
}
