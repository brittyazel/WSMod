// test_wide_map.c - where in its window the zone map goes with wide_map (src/fixes/wide_map/wide_map.c), on a stand-in
// for the game's function that has its mistake: it takes the map's size without the closest zoom's doubling
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"

#include "fixes/wide_map/wide_map.h"
#include "platform/game/image.h"
#include "platform/hook.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static constexpr uint32_t PLACE_RVA = 0x52b440;
static constexpr uint32_t SIZE_RVA = 0x52b4e1;

/// Where the game's window keeps its rectangle and its zoom.
enum { AREA_OFFSET = 0x2cc, ZOOM_OFFSET = 0x4f0, WINDOW_BYTES = 0x660 };

/// The zooms: CodeEnumDisplayMode.
enum { SUPER_PANNING = 1, PANNING = 2, SCALED = 3 };

typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} Rectangle;

typedef Rectangle* FindPlace(const uint8_t* window, Rectangle* place);

static uint32_t g_unknown_rva; ///< Where the game's code is that of another build; 0 for nowhere.
static bool g_hooks_work;
static FindPlace* g_detour; ///< What the feature hooked the game's function with.
static int32_t g_map_width; ///< The map's size without the closest zoom.
static int32_t g_map_height;

/// Puts one axis of the map in the middle of the window's, if it fits, as the game does.
///
/// @param start  The window's start; receives the map's.
/// @param end    The window's end; receives the map's.
/// @param size   The map's size.
static void center(int32_t* start, int32_t* end, const int32_t size) {
    if (size <= *end - *start) {
        *start += (*end - *start - size) / 2;
        *end = *start + size;
    }
}

/// The game's function, with its mistake.
///
/// @param window  The window.
/// @param place   Receives the rectangle.
/// @return `place`.
static Rectangle* game_find_place(const uint8_t* window, Rectangle* place) {
    memcpy(place, window + AREA_OFFSET, sizeof *place);
    if (g_map_width > 0) {
        center(&place->left, &place->right, g_map_width);
        center(&place->top, &place->bottom, g_map_height);
    }
    return place;
}

/// Stands in for platform/game/image's.
bool wsmod_game_image_matches(const uint32_t rva, const void* bytes, const size_t size) {
    CHECK(rva == PLACE_RVA || rva == SIZE_RVA);
    CHECK(bytes != nullptr && size >= 16);
    return rva != g_unknown_rva;
}

/// Stands in for platform/hook's: the feature's function is called by the test.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == PLACE_RVA);
    if (!g_hooks_work) {
        return false;
    }
    *original = (void*)game_find_place;
    g_detour = (FindPlace*)detour;
    return true;
}

/// Checks where the map goes.
///
/// @param zoom    The zoom.
/// @param area    The window's rectangle.
/// @param wanted  Where it should go.
/// @return True if it goes there, and the window was left as it was.
static bool goes_to(const int32_t zoom, const Rectangle area, const Rectangle wanted) {
    uint8_t* const window = calloc(1, WINDOW_BYTES);
    if (window == nullptr) {
        return false;
    }
    memcpy(window + AREA_OFFSET, &area, sizeof area);
    memcpy(window + ZOOM_OFFSET, &zoom, sizeof zoom);
    Rectangle place = {};
    const bool returns_place = g_detour(window, &place) == &place;
    const bool is_window_same = memcmp(window + AREA_OFFSET, &area, sizeof area) == 0;
    free(window);
    return returns_place && is_window_same && memcmp(&place, &wanted, sizeof place) == 0;
}

/// Another build, in either place, or a hook that fails, is left alone, and the log says so.
static void test_nothing_changed() {
    static const uint32_t PLACES[] = {PLACE_RVA, SIZE_RVA};
    g_hooks_work = true;
    for (size_t i = 0; i < sizeof PLACES / sizeof PLACES[0]; i++) {
        g_unknown_rva = PLACES[i];
        wsmod_wide_map_feature.apply(nullptr);
        CHECK(strstr(stand_in_log_last(), "not the build this knows, nothing changed") != nullptr);
        CHECK(g_detour == nullptr);
    }
    g_unknown_rva = 0;
    g_hooks_work = false;
    wsmod_wide_map_feature.apply(nullptr);
    CHECK(strstr(stand_in_log_last(), "failed, nothing changed") != nullptr);
    CHECK(g_detour == nullptr);
}

/// In the closest zoom the map fills every window that is not larger than twice its size.
static void test_closest_zoom() {
    g_map_width = 2048;
    g_map_height = 2048;
    const Rectangle wide = {0, 58, 3440, 1440};
    CHECK(goes_to(SUPER_PANNING, wide, wide));
    const Rectangle large = {0, 58, 3840, 2160}; // both ways larger than 2048
    CHECK(goes_to(SUPER_PANNING, large, large));
    const Rectangle small = {100, 158, 1700, 958};
    CHECK(goes_to(SUPER_PANNING, small, small));
    const Rectangle exact = {0, 0, 4096, 4096};
    CHECK(goes_to(SUPER_PANNING, exact, exact));
}

/// A window larger than twice the map has it in the middle, at twice its size.
static void test_very_wide() {
    g_map_width = 2048;
    g_map_height = 1024;
    const Rectangle area = {10, 58, 5130, 1440};
    const Rectangle wanted = {522, 58, 4618, 1440};
    CHECK(goes_to(SUPER_PANNING, area, wanted));
    const Rectangle tall = {0, 0, 2000, 2148};
    const Rectangle tall_wanted = {0, 50, 2000, 2098};
    CHECK(goes_to(SUPER_PANNING, tall, tall_wanted));
}

/// The other zooms stay as the game has them.
static void test_other_zooms() {
    g_map_width = 2048;
    g_map_height = 2048;
    const Rectangle wide = {0, 58, 3440, 1440};
    const Rectangle centered = {696, 58, 2744, 1440};
    CHECK(goes_to(PANNING, wide, centered));
    CHECK(goes_to(SCALED, wide, centered));
}

/// Without a map, or in a window of no size, the game gives the window's own rectangle, and it stays that.
static void test_no_map() {
    g_map_width = 0;
    g_map_height = 0;
    const Rectangle wide = {0, 58, 3440, 1440};
    CHECK(goes_to(SUPER_PANNING, wide, wide));
    const Rectangle none = {40, 40, 40, 40};
    CHECK(goes_to(SUPER_PANNING, none, none));
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_nothing_changed();
    g_hooks_work = true;
    wsmod_wide_map_feature.apply(nullptr);
    CHECK(g_detour != nullptr);
    if (g_detour != nullptr) {
        test_closest_zoom();
        test_very_wide();
        test_other_zooms();
        test_no_map();
    }
    return check_report();
}
