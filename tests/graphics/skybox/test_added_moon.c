// test_added_moon.c - skies given a moon as their files are unpacked (src/graphics/skybox/added_moon.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/graphics/skybox/added_moon.h"
#include "../../../src/graphics/skybox/sky_file.h"
#include "../../../src/platform/game/image.h"
#include "../../../src/platform/game/sky_models.h"
#include "../../../src/platform/game/sky_set.h"
#include "../../../src/platform/game/sky_things.h"
#include "../../../src/platform/hook.h"

#include <stdint.h>
#include <string.h>

typedef int32_t UnpackSky(const uint64_t* bounds, uint64_t data, uint8_t* file);
typedef void EndSky(uint8_t* sky);
static UnpackSky* g_unpack;
static EndSky* g_end;
static int32_t g_result; ///< What the game's unpacking says.
static unsigned g_ended;

/// The game's: the test's files are unpacked already.
static int32_t real_unpack([[maybe_unused]] const uint64_t* bounds, [[maybe_unused]] const uint64_t data,
                           [[maybe_unused]] uint8_t* file) {
    return g_result;
}

/// The game's.
static void real_end([[maybe_unused]] uint8_t* sky) {
    g_ended++;
}

/// Hands out the stand-ins.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    if (rva == 0x7d1000) {
        g_unpack = (UnpackSky*)detour;
        *original = (void*)real_unpack;
    }
    else {
        CHECK(rva == 0x7d1ae0);
        g_end = (EndSky*)detour;
        *original = (void*)real_end;
    }
    return true;
}

/// It is the build the hooks know.
bool wsmod_game_image_matches_pattern([[maybe_unused]] uint32_t rva, [[maybe_unused]] const char* pattern) {
    return true;
}

/// Where the test has it.
const uint8_t* wsmod_sky_file(const uint8_t* sky) {
    const uint8_t* file;
    memcpy(&file, sky + 0x8, sizeof file);
    return file;
}

// names are read in whole pieces of 64 bytes
alignas(64) static const wchar_t SUN[64] = L"Art\\Sky\\Celestial\\Sky_Celestial_StandardSun_White.m3";
alignas(64) static const wchar_t MIST[64] = L"Art\\Sky\\SkyBox\\Whitevale\\Sky_Whitevale_Mist_000.m3";
alignas(64) static const wchar_t HAZE[64] = L"Art\\Sky\\SkyBox\\Algoroc\\Sky_Algoroc_Haze_000.m3";
alignas(64) static const wchar_t CLOUDS[64] = L"Art\\Sky\\SkyBox\\Galeras\\Sky_Galeras_CloudCover_000.m3";
alignas(64) static const wchar_t MOON[64] = L"Art\\Sky\\SkyBox\\Algoroc\\SKY_Algoroc_Moon_000.m3";

static const uint32_t TIMES[2] = {0, 12 * 3600};
static const float DAY[2][4] = {{0.1f, 0.1f, 0.4f}, {0.9f, 0.9f, 0.8f}};
static const float ONE_MOOD[2][4] = {{0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}};

enum { FILES = 20, MOST = 70 };

alignas(8) static uint8_t g_files[FILES][0x300];
static WSModSkyFileModel g_listed[FILES][MOST];

/// Makes a file, as the game has it once it is unpacked.
///
/// @param file   Which.
/// @param paths  The names of its models.
/// @param count  How many of these.
/// @param whole  How many it lists: the rest are mist.
/// @param light  Its sunlight at midnight and noon.
static void make(const int file, const wchar_t* const paths[], const uint32_t count, const uint32_t whole,
                 const float light[2][4]) {
    memset(g_files[file], 0, sizeof g_files[file]);
    memset(g_listed[file], 0, sizeof g_listed[file]);
    for (uint32_t i = 0; i < whole; i++) {
        g_listed[file][i].layer = (uint16_t)(100 + i);
        g_listed[file][i].path = i < count ? paths[i] : MIST;
    }
    const WSModSkyFileModel* listed = g_listed[file];
    const uint32_t keys = 2;
    const uint32_t* times = TIMES;
    const float* colors = light[0];
    memcpy(g_files[file] + 0x2e8, &whole, sizeof whole);
    memcpy(g_files[file] + 0x2f0, &listed, sizeof listed);
    memcpy(g_files[file] + 0x288, &keys, sizeof keys);
    memcpy(g_files[file] + 0x290, &times, sizeof times);
    memcpy(g_files[file] + 0x298, &colors, sizeof colors);
}

/// What a file lists now.
///
/// @param file   Which.
/// @param count  Receives how many.
/// @return The first.
static const WSModSkyFileModel* listed_in(const int file, uint32_t* count) {
    const WSModSkyFileModel* models;
    memcpy(count, g_files[file] + 0x2e8, sizeof *count);
    memcpy(&models, g_files[file] + 0x2f0, sizeof models);
    return models;
}

/// Unpacks a file.
///
/// @param file  Which.
/// @return True if it has a list of ours then.
static bool gets_moon(const int file) {
    uint32_t before;
    uint32_t after;
    (void)listed_in(file, &before);
    CHECK(g_unpack(nullptr, 0, g_files[file]) == g_result);
    const WSModSkyFileModel* models = listed_in(file, &after);
    CHECK((models == g_listed[file]) == (after == before));
    return after == before + 1;
}

/// Ends the sky of a file.
///
/// @param file  Which.
static void end(const int file) {
    alignas(8) uint8_t sky[0x10] = {};
    const uint8_t* of = g_files[file];
    memcpy(sky + 0x8, &of, sizeof of);
    g_end(sky);
}

int main() {
    CHECK(wsmod_added_moon_install());
    const wchar_t* const whitevale[] = {HAZE, SUN, MIST};

    // Whitevale's: all it had stays where it was, and the moon is last
    make(0, whitevale, 3, 3, DAY);
    CHECK(gets_moon(0));
    uint32_t count;
    const WSModSkyFileModel* models = listed_in(0, &count);
    CHECK(count == 4 && memcmp(models, g_listed[0], 3 * sizeof models[0]) == 0);
    char name[WSMOD_MODEL_NAME_SIZE];
    size_t letters = 0;
    while (models[3].path[letters] != L'\0') {
        name[letters] = (char)(models[3].path[letters] | 0x20); // small, but for what is no letter
        letters++;
    }
    name[letters] = '\0';
    CHECK(wsmod_sky_kind(name) == WSMOD_SKY_THING_MOON);
    CHECK(models[3].path_length == letters + 1 && models[3].layer == 386);
    // clear at every hour: the game never shows it, and sky_places does by night
    CHECK(models[3].key_count == 1 && models[3].times[0] == 0 && models[3].keys[0].alpha == 0.0f);
    CHECK(models[3].keys[0].color[2] > 0.0f);

    // no other: one with a moon, one without a sun, one of one mood, one that is no sky's file
    const wchar_t* const with_moon[] = {SUN, MIST, MOON};
    make(1, with_moon, 3, 3, DAY);
    CHECK(!gets_moon(1));
    const wchar_t* const no_sun[] = {MIST, HAZE};
    make(1, no_sun, 2, 2, DAY);
    CHECK(!gets_moon(1));
    make(1, whitevale, 3, 3, ONE_MOOD);
    CHECK(!gets_moon(1));
    make(1, whitevale, 3, 0, DAY);
    CHECK(!gets_moon(1));
    make(1, whitevale, 3, 3, DAY);
    g_result = -1;
    CHECK(!gets_moon(1));
    g_result = 0;

    // nor one whose clouds are drawn before the moon; one whose clouds come after it does
    const wchar_t* const cloudy[] = {SUN, CLOUDS};
    make(1, cloudy, 2, 2, DAY);
    g_listed[1][1].layer = 385;
    CHECK(!gets_moon(1));
    g_listed[1][1].layer = 386;
    CHECK(gets_moon(1));
    end(1);

    // a list as long as there is room for, and one that is longer
    make(1, whitevale, 3, 63, DAY);
    CHECK(gets_moon(1));
    end(1);
    make(1, whitevale, 3, 64, DAY);
    CHECK(!gets_moon(1));

    // sixteen at once, each with its own; one more goes without until one of them has ended
    for (int i = 1; i < 16; i++) {
        make(i, whitevale, 3, 3, DAY);
        CHECK(gets_moon(i));
        for (int k = 0; k < i; k++) {
            uint32_t of_each;
            CHECK(listed_in(k, &of_each) != listed_in(i, &count));
        }
    }
    make(16, whitevale, 3, 3, DAY);
    CHECK(!gets_moon(16));
    make(5, whitevale, 3, 3, DAY); // another file where one was: it takes that one's
    CHECK(gets_moon(5));
    g_ended = 0;
    end(7);
    end(17); // it had none
    CHECK(g_ended == 2);
    CHECK(gets_moon(16));
    make(17, whitevale, 3, 3, DAY);
    CHECK(!gets_moon(17));
    return check_report();
}
