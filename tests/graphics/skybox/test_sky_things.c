// test_sky_things.c - what is known of the skies' models, and for how long (src/graphics/skybox/sky_things.c), and how
// many can have a matrix of ours (model_matrices.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/graphics/skybox/model_matrices.h"
#include "../../../src/graphics/skybox/sky_things.h"
#include "../../../src/graphics/skybox/sun_disc.h"
#include "../../../src/platform/game/image.h"
#include "../../../src/platform/hook.h"
#include "../../../src/platform/log.h"
#include "../../../src/platform/memory.h"

#include <stdint.h>
#include <string.h>

static int g_logged;

/// Counts the lines.
void wsmod_log([[maybe_unused]] const char* format, ...) {
    g_logged++;
}

/// Reads this program's own memory, but for the first page.
bool wsmod_memory_read(const uint64_t address, void* buffer, const size_t size) {
    if (address < 0x1000) {
        return false;
    }
    memcpy(buffer, (const void*)(uintptr_t)address, size);
    return true;
}

/// Straight ahead on every model.
bool wsmod_sun_disc([[maybe_unused]] const uint8_t* scene, [[maybe_unused]] const uint64_t model, float to_disc[3]) {
    to_disc[0] = 0.0f;
    to_disc[1] = 0.0f;
    to_disc[2] = -1.0f;
    return true;
}

/// Not asked for here.
bool wsmod_game_image_matches_pattern([[maybe_unused]] uint32_t rva, [[maybe_unused]] const char* pattern) {
    return false;
}

/// Not asked for here.
bool wsmod_hook_install([[maybe_unused]] uint32_t rva, [[maybe_unused]] void* detour,
                        [[maybe_unused]] void** original) {
    return false;
}

enum { MODELS = 400 };
alignas(8) static uint8_t g_models[MODELS][0x100];
alignas(8) static uint8_t g_resources[MODELS][0x20];
static uint16_t g_names[MODELS][64];

/// Makes a model.
///
/// @param model  Which.
/// @param name   Its file's name.
static void make(const int model, const char* name) {
    static const float turned_no_way[4][4] = {{1.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    const void* resource = g_resources[model];
    const void* text = g_names[model];
    memset(g_names[model], 0, sizeof g_names[model]);
    for (size_t i = 0; name[i]; i++) {
        g_names[model][i] = (uint16_t)name[i];
    }
    memcpy(g_models[model] + 0x38, &resource, sizeof resource);
    memcpy(g_models[model] + 0x50, turned_no_way, sizeof turned_no_way);
    memcpy(g_resources[model] + 0x18, &text, sizeof text);
}

/// What a model is.
///
/// @param model  Which.
/// @return It.
static const WSModSkyThing* ask(const int model) {
    return wsmod_sky_thing((uint64_t)(uintptr_t)g_models[model]);
}

int main() {
    make(0, "Sky_Celestial_StandardSun_White.m3");
    for (int i = 1; i < MODELS; i++) {
        make(i, "Sky_Algoroc_Haze_000.m3");
    }

    // three of the game's fullest skies at once, and then one zone after another past a sky that stays: where the
    // sun's disc is stays known all the while
    for (int frame = 0; frame < 20; frame++) {
        for (int i = 0; i < 3 * 48; i++) {
            CHECK(ask(i));
        }
        CHECK(ask(0)->measured == (frame > 0));
        wsmod_sky_things_measure(g_models[0]);
        wsmod_sky_things_age();
    }
    for (int frame = 0; frame < 3000; frame++) {
        const int zone = 48 + frame / 100 % 7 * 48;
        for (int i = 0; i < 48; i++) {
            CHECK(ask(i) && ask(zone + i));
        }
        CHECK(ask(0)->measured);
        wsmod_sky_things_measure(g_models[0]);
        wsmod_sky_things_age();
    }
    CHECK(g_logged == 0);

    // once its sky is gone a model is forgotten, and what comes to be there is looked at
    make(1, "Sky_Algoroc_Moon_000.m3");
    CHECK(ask(1)->kind == WSMOD_SKY_THING_OTHER);
    for (int frame = 0; frame < 3; frame++) {
        CHECK(ask(0));
        wsmod_sky_things_age();
    }
    CHECK(!wsmod_sky_thing_seen((uint64_t)(uintptr_t)g_models[1]));
    CHECK(ask(1)->kind == WSMOD_SKY_THING_MOON);

    // more than there is room for are left alone, and the log says so once; those known stay
    int known = 0;
    for (int i = 0; i < MODELS; i++) {
        known += ask(i) ? 1 : 0;
    }
    CHECK(known == 256 && g_logged == 1 && ask(0)->measured);
    wsmod_sky_things_drop();
    CHECK(!wsmod_sky_thing_seen((uint64_t)(uintptr_t)g_models[0]) && !ask(0)->measured);

    // four skies with 8 matrices each, and one too many
    for (uint64_t model = 1; model <= 32; model++) {
        CHECK(wsmod_model_matrix(model));
    }
    CHECK(g_logged == 1 && !wsmod_model_matrix(33) && !wsmod_model_matrix(34) && g_logged == 2);
    CHECK(wsmod_model_matrix(7));
    return check_report();
}
