// added_moon.c - the hooks on FUN_1407d1000 and FUN_1407d1ae0 (see added_moon.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "added_moon.h"

#include "sky_file.h"

#include "../../platform/game/image.h"
#include "../../platform/game/sky_day.h"
#include "../../platform/game/sky_models.h"
#include "../../platform/game/sky_set.h"
#include "../../platform/game/sky_things.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <windows.h>

#include <stddef.h>
#include <string.h>

static constexpr uint32_t UNPACK_SKY_RVA = 0x7d1000;
#define UNPACK_SKY_START "48 89 5C 24 10 48 89 74 24 18 57 48 83 EC 20 41 81 38 59 4B 53 58 49 8B F0 48 8B DA"
static constexpr uint32_t END_SKY_RVA = 0x7d1ae0;
#define END_SKY_START "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 56 41 57 48 83 EC 30 48 8D 05"

/// FUN_1407d1000: makes a sky's file ready where it was read to, its offsets into pointers. Each sky has its own.
///
/// @param bounds  Where the file begins and ends.
/// @param data    What its offsets count from.
/// @param file    The file.
/// @return Below 0 if it is no such file.
typedef int32_t UnpackSky(const uint64_t* bounds, uint64_t data, uint8_t* file);
static UnpackSky unpack_sky_detour;
static UnpackSky* g_real_unpack_sky;

/// FUN_1407d1ae0: gives back all that a sky has, its file too. It does not look at the file's list of models.
///
/// @param sky  The sky.
typedef void EndSky(uint8_t* sky);
static EndSky end_sky_detour;
static EndSky* g_real_end_sky;

/// The moon as the file of Whitevale_SZ_Arcterra has it at midnight, the one sky of Whitevale that goes around and has
/// one: its model and its color. Clear, so that the game never shows it by itself.
static const wchar_t MOON_PATH[] = L"Art\\Sky\\SkyBox\\NorthernWilds\\Sky_NorthernWilds_Moon_000.m3";
static const uint32_t MOON_TIMES[1] = {0};
static const WSModSkyFileKey MOON_KEYS[1] = {
        {.angles = {15.0f, 53.0f}, .color = {0.44f, 0.69f, 0.74f}, .alpha = 0.0f},
    };
/// What the names of models have that cover a sky. (Whitevale's swirl and its clouds at the horizon do not.)
static const char* const COVERS[] = {"cloudcover", "_clouds_", "canopy"};

/// The game's fullest sky has 48 models. The list of one that had more than there is room for stays as it is.
static constexpr uint32_t MOST_LISTED = 64;
/// How many skies with a moon of ours there can be at once. The game has a few there at a time.
static constexpr size_t MOST_SKIES = 16;

/// A longer list, in place of the one in a sky's file.
typedef struct {
    const uint8_t* file; ///< Whose it is; nullptr: nobody's.
    WSModSkyFileModel models[MOST_LISTED];
} List;

static List g_lists[MOST_SKIES];
static SRWLOCK g_lock = SRWLOCK_INIT; ///< Over g_lists: which thread gives a sky back is not known.

/// Whether a model covers the sky, but is drawn before the moon: that would stand in front of it.
///
/// @param model  The model, as its file lists it.
/// @param name   Its name, in lower case.
/// @return True if so.
static bool covers_behind_moon(const WSModSkyFileModel* model, const char* name) {
    if (model->layer >= WSMOD_SKY_FILE_MOON_LAYER) {
        return false;
    }
    for (size_t i = 0; i < sizeof COVERS / sizeof COVERS[0]; i++) {
        if (strstr(name, COVERS[i])) {
            return true;
        }
    }
    return false;
}

/// Whether a sky goes around, has no moon, and can be given one.
///
/// @param file    Its file, unpacked.
/// @param models  The models it lists.
/// @param count   How many.
/// @return True if so.
static bool lacks_moon(const uint8_t* file, const WSModSkyFileModel* models, const uint32_t count) {
    bool sun = false;
    for (uint32_t i = 0; i < count; i++) {
        char name[WSMOD_MODEL_NAME_SIZE];
        if (!wsmod_game_name_at((uint64_t)(uintptr_t)models[i].path, name)) {
            return false;
        }
        const WSModSkyKind kind = wsmod_sky_kind(name);
        if (kind == WSMOD_SKY_THING_MOON || covers_behind_moon(&models[i], name)) {
            return false;
        }
        sun = sun || kind == WSMOD_SKY_THING_SUN;
    }
    return sun && wsmod_sky_has_day(file);
}

/// Finds a list that is nobody's, or the one a file at this place had: that is gone if another is being unpacked there.
/// Under g_lock.
///
/// @param file  The file.
/// @return It; nullptr if all are in use.
static List* list_for(const uint8_t* file) {
    List* unused = nullptr;
    for (size_t i = 0; i < MOST_SKIES; i++) {
        if (g_lists[i].file == file) {
            return &g_lists[i];
        }
        if (!g_lists[i].file && !unused) {
            unused = &g_lists[i];
        }
    }
    return unused;
}

/// Gives a sky a moon: its file gets a list that is longer by one. What is listed before it keeps its place, as the file
/// says by that which one is its sun.
///
/// @param file    The file.
/// @param models  The models it lists.
/// @param count   How many.
static void add_moon(uint8_t* file, const WSModSkyFileModel* models, const uint32_t count) {
    AcquireSRWLockExclusive(&g_lock);
    List* list = list_for(file);
    if (list) {
        list->file = file;
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (!list) {
        static bool said;
        if (!said) {
            said = true;
            wsmod_log("skybox: over %u skies with an added moon at once, the rest have none", (unsigned)MOST_SKIES);
        }
        return;
    }
    memcpy(list->models, models, count * sizeof models[0]);
    const WSModSkyFileModel moon = {
            .layer = WSMOD_SKY_FILE_MOON_LAYER,
            .path_length = sizeof MOON_PATH / sizeof MOON_PATH[0],
            .path = MOON_PATH,
            .key_count = 1,
            .times = MOON_TIMES,
            .keys = MOON_KEYS,
        };
    list->models[count] = moon;
    const uint32_t longer = count + 1;
    const WSModSkyFileModel* listed = list->models;
    memcpy(file + WSMOD_SKY_FILE_MODEL_COUNT, &longer, sizeof longer);
    memcpy(file + WSMOD_SKY_FILE_MODELS, &listed, sizeof listed);
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("skybox: a sky without a moon is given one");
    }
}

/// Replacement for FUN_1407d1000 (see UnpackSky): the game's, then the moon.
///
/// @param bounds  Passed through.
/// @param data    Passed through.
/// @param file    The file.
/// @return The game's.
static int32_t unpack_sky_detour(const uint64_t* bounds, const uint64_t data, uint8_t* file) {
    const int32_t result = g_real_unpack_sky(bounds, data, file);
    if (result < 0) {
        return result;
    }
    uint32_t count;
    memcpy(&count, file + WSMOD_SKY_FILE_MODEL_COUNT, sizeof count);
    const WSModSkyFileModel* models = (const WSModSkyFileModel*)wsmod_pointer_at(file + WSMOD_SKY_FILE_MODELS);
    if (models && count > 0 && count < MOST_LISTED && lacks_moon(file, models, count)) {
        add_moon(file, models, count);
    }
    return result;
}

/// Replacement for FUN_1407d1ae0 (see EndSky): its list is nobody's again, then the game's. In this order: once the
/// file's memory is given back, another thread may unpack the next one there.
///
/// @param sky  The sky.
static void end_sky_detour(uint8_t* sky) {
    const uint8_t* file = wsmod_sky_file(sky);
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < MOST_SKIES; i++) {
        if (g_lists[i].file == file) {
            g_lists[i].file = nullptr;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    g_real_end_sky(sky);
}

/// The one that gives back first: without it none may be given.
bool wsmod_added_moon_install() {
    return wsmod_game_image_matches_pattern(UNPACK_SKY_RVA, UNPACK_SKY_START) &&
        wsmod_game_image_matches_pattern(END_SKY_RVA, END_SKY_START) &&
        wsmod_hook_install(END_SKY_RVA, (void*)end_sky_detour, (void**)&g_real_end_sky) &&
        wsmod_hook_install(UNPACK_SKY_RVA, (void*)unpack_sky_detour, (void**)&g_real_unpack_sky);
}
