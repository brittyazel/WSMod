// test_sky_things.c - what is known of the skies' models, and for how long (src/platform/game/sky_things.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/platform/game/sky_things.h"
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

enum { MODELS = 400 };

alignas(8) static uint8_t g_models[MODELS][0x100];
alignas(8) static uint8_t g_resources[MODELS][0x20];
alignas(64) static uint16_t g_names[MODELS][64]; ///< Names are read in whole pieces of 64 bytes.

/// Makes a model.
///
/// @param model  Which.
/// @param name   Its file's name.
static void make(const int model, const char* name) {
    const void* resource = g_resources[model];
    const void* text = g_names[model];
    memset(g_names[model], 0, sizeof g_names[model]);
    for (size_t i = 0; name[i]; i++) {
        g_names[model][i] = (uint16_t)name[i];
    }
    memcpy(g_models[model] + 0x38, &resource, sizeof resource);
    memcpy(g_resources[model] + 0x18, &text, sizeof text);
}

/// What a model is.
///
/// @param model  Which.
/// @return It.
static WSModSkyThing* ask(const int model) {
    return wsmod_sky_thing((uint64_t)(uintptr_t)g_models[model]);
}

int main() {
    make(0, "Sky_Celestial_StandardSun_White.m3");
    for (int i = 1; i < MODELS; i++) {
        make(i, "Sky_Algoroc_Haze_000.m3");
    }

    // what the names say
    static const struct {
        const char* name;
        WSModSkyKind kind;
        float apart;
    } SAID[] = {
            {"Art\\Sky\\Celestial\\Sky_Celestial_StandardSun_White.m3", WSMOD_SKY_THING_SUN, 2.0f},
            {"Sky_Celestial_Sun_Tiny_000.m3", WSMOD_SKY_THING_SUN, 1.0f},
            {"Sky_Celestial_Moon_White.m3", WSMOD_SKY_THING_MOON, 0.0f},
            {"Sky_Glare_AdvancedSunGlare_White.m3", WSMOD_SKY_THING_GLARE, 0.0f},
            {"Sky_Glare_AdvancedSunGlare_Yellow_Small.m3", WSMOD_SKY_THING_SUN_GLARE, 0.0f},
            {"Sky_LunarFlames_000.m3", WSMOD_SKY_THING_MOON_FLAMES, 0.0f},
            {"SKY_Celestion_Canopy_000.m3", WSMOD_SKY_THING_CANOPY, 0.0f},
            {"Sky_Algoroc_Ring_000.m3", WSMOD_SKY_THING_RING, 0.0f},
            {"Sky_Algoroc_Ring_001.m3", WSMOD_SKY_THING_INNER_RING, 0.0f},
            {"Sky_Algoroc_Ring_003.m3", WSMOD_SKY_THING_RING_AROUND, 0.0f},
            {"Sky_Algoroc_Nebula_000.m3", WSMOD_SKY_THING_GREEN_NEBULA, 0.0f},
            {"Sky_HalonRing_PlanetSmaller_000.m3", WSMOD_SKY_THING_OTHER, 0.0f},
            {"Sky_HalonRing_PlasmaField_001.m3", WSMOD_SKY_THING_STARS, 0.0f},
            {"Sky_Galeras_PlanetSmall_000.m3", WSMOD_SKY_THING_PLANET, -30.0f},
            {"Sky_NorthernWilds_Planet_001.m3", WSMOD_SKY_THING_PLANET, 0.0f},
            {"", WSMOD_SKY_THING_OTHER, 0.0f},
        };
    for (size_t i = 0; i < sizeof SAID / sizeof SAID[0]; i++) {
        make(MODELS - 1 - (int)i, SAID[i].name);
        const WSModSkyThing* thing = ask(MODELS - 1 - (int)i);
        CHECK(thing && thing->kind == SAID[i].kind && thing->apart == SAID[i].apart);
    }
    for (size_t i = 0; i < sizeof SAID / sizeof SAID[0]; i++) {
        make(MODELS - 1 - (int)i, "Sky_Algoroc_Haze_000.m3");
    }
    for (int round = 0; round < 9; round++) {
        wsmod_sky_things_age();
    }
    CHECK(!wsmod_sky_thing_at(0)); // no sky had them for so long

    // three of the game's fullest skies at once, and then one zone after another past a sky that stays: what was
    // noted with its sun stays there all the while, though two features end a round in each frame
    for (int frame = 0; frame < 20; frame++) {
        for (int i = 0; i < 3 * 48; i++) {
            CHECK(ask(i));
        }
        CHECK(ask(0)->measured == (frame > 0));
        ask(0)->measured = true;
        wsmod_sky_things_age();
        wsmod_sky_things_age();
    }
    for (int frame = 0; frame < 3000; frame++) {
        const int zone = 48 + frame / 100 % 7 * 48;
        for (int i = 0; i < 48; i++) {
            CHECK(ask(i) && ask(zone + i));
        }
        CHECK(ask(0)->measured);
        ask(0)->measured = true;
        wsmod_sky_things_age();
        wsmod_sky_things_age();
    }
    CHECK(g_logged == 0);

    // once its sky is gone a model is forgotten, and what comes to be there is looked at
    make(1, "Sky_Algoroc_Moon_000.m3");
    CHECK(ask(1)->kind == WSMOD_SKY_THING_OTHER);
    for (int round = 0; round < 9; round++) {
        CHECK(ask(0));
        wsmod_sky_things_age();
    }
    CHECK(ask(1)->kind == WSMOD_SKY_THING_MOON);

    // more than there is room for are left alone, and the log says so once; those known stay
    int known = 0;
    for (int i = 0; i < MODELS; i++) {
        known += ask(i) ? 1 : 0;
    }
    CHECK(known == 256 && g_logged == 1 && ask(0)->measured);
    return check_report();
}
