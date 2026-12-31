// wide_map.c - the hook on the game's function that says where in its window the map goes (see wide_map.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "wide_map.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stddef.h>
#include <stdint.h>

/// The start of the function, with where it reads the window's rectangle.
static constexpr uint32_t PLACE_RVA = 0x52b440;
static constexpr uint8_t PLACE_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x41, 0x56,
        0x41, 0x57, 0x48, 0x83, 0xec, 0x40, 0x44, 0x8b, 0xb1, 0xcc, 0x02, 0x00, 0x00, 0x44, 0x8b, 0xb9, 0xd4, 0x02,
        0x00, 0x00, 0x8b, 0xb9, 0xd0, 0x02, 0x00, 0x00, 0x8b, 0xa9, 0xd8, 0x02, 0x00, 0x00,
    };

/// Where it takes the map's size, the same for every zoom, and then looks at the zoom.
static constexpr uint32_t SIZE_RVA = 0x52b4e1;
static constexpr uint8_t SIZE_BYTES[] = {
        0x83, 0xf8, 0x03, 0x7f, 0x27, 0x48, 0x83, 0xb9, 0x80, 0x04, 0x00, 0x00, 0x00, 0x0f, 0x84, 0x24, 0x01, 0x00,
        0x00, 0x48, 0x8d, 0x54, 0x24, 0x20, 0xe8, 0x12, 0x03, 0x00, 0x00, 0x44, 0x8b, 0x40, 0x08, 0x8b, 0x48, 0x0c,
        0x44, 0x2b, 0x00, 0x2b, 0x48, 0x04, 0xeb, 0x09, 0x8b, 0x4c, 0x24, 0x64, 0x44, 0x8b, 0x44, 0x24, 0x60, 0x83,
        0xbe, 0xf0, 0x04, 0x00, 0x00, 0x02,
    };

static constexpr int32_t CLOSEST_ZOOM = 1; ///< CodeEnumDisplayMode.SuperPanning
static constexpr int32_t CLOSEST_ZOOM_SCALE = 2; ///< How much larger the game draws the map there.

/// A rectangle in pixels.
typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} Rectangle;

/// What is used of the game's ZoneMapWindow.
typedef struct {
    uint8_t unused_0[0x2cc];
    Rectangle area; ///< The window's own.
    uint8_t unused_1[0x4f0 - 0x2dc];
    int32_t zoom; ///< CodeEnumDisplayMode
} MapWindow;

static_assert(offsetof(MapWindow, area) == 0x2cc && offsetof(MapWindow, zoom) == 0x4f0);

/// FUN_14052b440: works out where in its window the map is drawn.
///
/// @param window  The window.
/// @param place   Receives the rectangle: the window's own on an axis where the map is larger.
/// @return `place`.
typedef Rectangle* FindPlace(const MapWindow* window, Rectangle* place);

static FindPlace find_place_detour;
static FindPlace* g_real_find_place;

/// Widens what the game made of one axis to the size the map has in the closest zoom.
///
/// @param window_start  Where the window starts.
/// @param window_end    Where it ends.
/// @param start         Where the map starts, by its size without the zoom; receives where it does with it.
/// @param end           The same for its end.
static void widen(const int32_t window_start, const int32_t window_end, int32_t* start, int32_t* end) {
    const int32_t window_size = window_end - window_start;
    const int32_t unzoomed_size = *end - *start;
    if (unzoomed_size >= window_size) {
        return; // it fills the window as it is
    }
    const int32_t map_size = unzoomed_size * CLOSEST_ZOOM_SCALE;
    if (map_size >= window_size) {
        *start = window_start;
        *end = window_end;
        return;
    }
    *start = window_start + (window_size - map_size) / 2;
    *end = *start + map_size;
}

/// Replacement for FUN_14052b440 (see FindPlace).
///
/// @param window  The window.
/// @param place   Receives the rectangle.
/// @return `place`.
static Rectangle* find_place_detour(const MapWindow* window, Rectangle* place) {
    Rectangle* const result = g_real_find_place(window, place);
    if (window->zoom == CLOSEST_ZOOM) {
        widen(window->area.left, window->area.right, &place->left, &place->right);
        widen(window->area.top, window->area.bottom, &place->top, &place->bottom);
    }
    return result;
}

/// Checks the game's code, then hooks it.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_game_image_matches(PLACE_RVA, PLACE_BYTES, sizeof PLACE_BYTES) ||
        !wsmod_game_image_matches(SIZE_RVA, SIZE_BYTES, sizeof SIZE_BYTES)) {
        wsmod_log("wide_map: the code that places the map is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_hook_install(PLACE_RVA, (void*)find_place_detour, (void**)&g_real_find_place)) {
        wsmod_log("wide_map: hooking the code that places the map failed, nothing changed");
        return;
    }
    wsmod_log("wide_map: the map fills its window in the closest zoom");
}

const WSModFeature wsmod_wide_map_feature = {
        .name = "wide_map",
        .enabled_by_default = true,
        .description =
        "# On by default. Zoomed all the way in, the game cuts the zone map off at 2048 pixels, with black bars beside it\n"
        "# on a wider screen. This has it fill the screen.\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
