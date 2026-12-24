// test_sky_suns.c - host unit tests of `lighting`'s `sky_suns`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lighting/sky_suns.h"

#include <string.h>

/// Stand-ins: a sky, its array of models, the models, what they were loaded from and the names.
static alignas(8) uint8_t g_sky[0x200];
static alignas(8) uint8_t g_places[4][0x20];
static alignas(8) uint8_t g_models[4][0x40];
static alignas(8) uint8_t g_resources[4][0x20];
static alignas(64) uint16_t g_names[3][128]; ///< Room after each: a name is read in pieces.

/// Puts a pointer into memory.
///
/// @param at       Where.
/// @param pointer  The pointer.
static void put(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Gives one of the models a colour, as the game does.
///
/// @param model  Which.
/// @param red    The colour, of which green and blue are half and a quarter.
static void colour(const size_t model, const float red) {
    const float rgba[4] = {red, red * 0.5f, red * 0.25f, 0.9f};
    memcpy(g_places[model] + 0x10, rgba, sizeof rgba);
}

/// Checks one of the models' colour.
///
/// @param model  Which.
/// @param red    What it should be, green and blue in the same shares; the fourth is as given.
/// @return True if it is.
static bool has(const size_t model, const float red) {
    float rgba[4];
    memcpy(rgba, g_places[model] + 0x10, sizeof rgba);
    return rgba[0] == red && rgba[1] == red * 0.5f && rgba[2] == red * 0.25f && rgba[3] == 0.9f;
}

/// Reads memory, but for what is at BAD: as an address that is none does, or one that is not a number the machine takes.
static constexpr uint64_t BAD = 0xffffffffffffff00;
static unsigned g_reads;
static bool read_memory(const uint64_t address, void* out, const size_t size) {
    g_reads++;
    if (address >= BAD || address < 0x10000) {
        return false;
    }
    memcpy(out, (const void*)(uintptr_t)address, size);
    return true;
}

/// Which names are suns', and which skies are painted.
static void test_names() {
    CHECK(wsmod_sky_is_sun(u"Art\\Sky\\Celestial\\Sky_Celestial_StandardSun_White.M3"));
    CHECK(wsmod_sky_is_sun(u"Art\\Sky\\Celestial\\Sky_Celestial_Sun_Tiny_000.m3"));
    CHECK(!wsmod_sky_is_sun(u"Art\\Sky\\Celestial\\Sky_Celestial_Moon_White.m3"));
    CHECK(!wsmod_sky_is_sun(u"Art\\Sky\\Glare\\Sky_Glare_AdvancedSunGlare_White.m3"));
    CHECK(!wsmod_sky_is_sun(nullptr) && !wsmod_sky_is_sun(u""));
    CHECK(wsmod_sky_is_painting(u"Art\\Sky\\SkyBox\\Celestion\\SKY_Celestion_Canopy_000.m3"));
    CHECK(!wsmod_sky_is_painting(u"Art\\Sky\\SkyBox\\Algoroc\\SKY_Algoroc_Haze_000.m3"));
    CHECK(!wsmod_sky_is_painting(nullptr));
}

/// The suns alone get brighter, once for each time the game sets their colour. One that is not loaded is passed over,
/// and so is one whose file is not there yet, wherever its pointers lead; it is asked again. Names are not read each
/// time.
static void test_brighten() {
    static const uint16_t* const names[4] = {
            u"Art\\Sky\\SkyBox\\Celestion\\SKY_Celestion_Canopy_000.m3",
            u"Art\\Sky\\Celestial\\Sky_Celestial_Sun_000.m3",
            u"Art\\Sky\\Celestial\\Sky_Celestial_Sun_Tiny_000.m3",
            nullptr,
        };
    for (size_t i = 0; i < 3; i++) {
        for (size_t at = 0; names[i][at] != 0; at++) {
            g_names[i][at + i] = names[i][at]; // each starts at another place in its first piece
        }
    }
    for (size_t i = 0; i < 4; i++) {
        put(g_resources[i] + 0x18, i == 3 ? nullptr : &g_names[i][i]);
        put(g_models[i] + 0x38, g_resources[i]);
        put(g_places[i], i == 3 ? nullptr : g_models[i]);
        colour(i, 0.5f);
    }
    put(g_models[0] + 0x38, (const void*)(uintptr_t)(BAD + 1)); // what crashed the game as a world was entered
    put(g_resources[2] + 0x18, nullptr);
    put(g_sky + 0x118, g_places);
    uint64_t count = 4;
    memcpy(g_sky + 0x120, &count, sizeof count);
    WSModSkyFound found = wsmod_sky_suns_brighten(g_sky, 4.0f, read_memory);
    CHECK(found.suns == 1 && !found.painted && has(0, 0.5f) && has(1, 2.0f) && has(2, 0.5f) && has(3, 0.5f));
    put(g_models[0] + 0x38, g_resources[0]);
    put(g_resources[2] + 0x18, &g_names[2][2]);
    found = wsmod_sky_suns_brighten(g_sky, 4.0f, read_memory);
    CHECK(found.suns == 2 && found.painted && has(0, 0.5f) && has(1, 2.0f) && has(2, 2.0f));
    g_reads = 0;
    colour(1, 0.25f);
    found = wsmod_sky_suns_brighten(g_sky, 4.0f, read_memory);
    CHECK(found.suns == 2 && has(1, 1.0f) && has(2, 2.0f) && g_reads == 0); // the game left the other as it was
    count = 1000000;
    memcpy(g_sky + 0x120, &count, sizeof count);
    CHECK(wsmod_sky_suns_brighten(g_sky, 4.0f, read_memory).suns == 0);
    put(g_sky + 0x118, nullptr);
    CHECK(wsmod_sky_suns_brighten(g_sky, 4.0f, read_memory).suns == 0);
}

/// Runs both.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_names();
    test_brighten();
    return check_report();
}
