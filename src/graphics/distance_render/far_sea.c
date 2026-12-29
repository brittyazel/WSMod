// far_sea.c - see far_sea.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "far_sea.h"

#include "far_camera.h"
#include "land_ground.h"
#include "sea_drawing.h"
#include "sea_map.h"
#include "sea_squares.h"

#include "../../platform/game/image.h"
#include "../../platform/game/map_squares.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// FUN_140363090 and FUN_1403638c0: a scene's water, first how far away it is, then its surface (the thread that
/// renders, once a picture each, from FUN_14035ff70).
///
/// @param scene  The scene.
/// @return An HRESULT.
typedef uint64_t DrawWater(uint8_t* scene);
static constexpr uint32_t DRAW_DISTANCE_RVA = 0x363090;
#define DRAW_DISTANCE_START "48 89 5C 24 18 56 57 41 55 41 56 41 57 48 83 EC 50 4C 8D B1 B8 12 00 00 48 8B F1"
static constexpr uint32_t DRAW_SURFACE_RVA = 0x3638c0;
#define DRAW_SURFACE_START "40 53 48 83 EC 60 48 83 B9 C0 12 00 00 00 48 8B D9 75 12 48 83 B9 D8 12 00 00 00"

/// Where a scene has what the sea is like (a pointer; nullptr: the usual), and whether the camera is under water (an
/// int); and where that has which of the kinds of water there are it is (a uint32_t).
static constexpr size_t SCENE_SEA_LOOK = 0x12c8;
static constexpr size_t SCENE_UNDER_WATER = 0x10f0;
static constexpr size_t LOOK_KIND = 0x24;

/// So long new squares of the map wait at most before the sea is worked out with them, in milliseconds.
static constexpr uint64_t LONGEST_WAIT_MS = 500;

static DrawWater draw_distance_detour;
static DrawWater draw_surface_detour;
static DrawWater* g_real_draw_distance;
static DrawWater* g_real_draw_surface;

static bool g_made; ///< All is there to draw it with.
static bool g_on;
static const uint8_t* g_drawn; ///< The scene in whose picture the far sea is; nullptr: in none.

/// Works out where the sea is, when squares of the map have come or gone or the player is in another. That takes up to
/// a millisecond, and as the player goes some ten come one after the other, more than two kilometers away: it is done
/// once all are there, or from time to time.
///
/// @param map     The sea.
/// @param middle  Where the player is, in the world.
/// @return True if it is another.
static bool settle(WSModSeaMap* map, const float middle[3]) {
    static uint64_t last_ms;
    const uint64_t now_ms = GetTickCount64();
    if (!wsmod_map_squares_there().all && now_ms - last_ms < LONGEST_WAIT_MS) {
        return false;
    }
    if (!wsmod_sea_map_settle(map, middle[0], middle[2])) {
        return false;
    }
    last_ms = now_ms;
    return true;
}

/// Works out how much of each kind of wave there is around, when the sea around is another or its waves are.
///
/// @param map      The sea.
/// @param settled  The sea around is another.
static void update_shares(const WSModSeaMap* map, const bool settled) {
    static WSModSeaShares shares; // 230 KB
    static uint32_t kinds[WSMOD_CELL_WAVES];
    static bool pending;
    const WSModSeaWaves* from = wsmod_sea_squares_waves();
    pending = pending || settled;
    if (from->kinds <= WSMOD_NO_WAVES) {
        return;
    }
    const WSModCellWaves* waves = wsmod_sea_waves_at(map, from->column, from->row);
    if (!pending && (!waves || memcmp(kinds, waves->kinds, sizeof kinds) == 0)) {
        return;
    }
    if (waves) {
        // else those of before, or by their places alone
        memcpy(kinds, waves->kinds, sizeof kinds);
    }
    pending = false;
    wsmod_sea_shares(map, kinds, shares);
    wsmod_sea_drawing_set_shares(shares);
}

/// Whether any of the sea can be seen, from above it: from below it ends in the water's own fog.
///
/// @param scene   The scene.
/// @param map     The sea.
/// @param camera  How the scene is seen.
/// @return True if so.
static bool shows(const uint8_t* scene, const WSModSeaMap* map, const WSModFarConstants* camera) {
    const bool under_water = wsmod_number_at(scene, SCENE_UNDER_WATER) != 0;
    if (under_water || camera->middle[1] + camera->eye[1] <= WSMOD_SEA_LEVEL_M) {
        return false;
    }
    WSModSeaView view = {.hidden = wsmod_scene_view_box_hidden, .scene = scene};
    memcpy(view.middle, camera->middle, sizeof view.middle);
    memcpy(view.to_clip, camera->to_clip, sizeof view.to_clip);
    return wsmod_sea_shows(map, &view);
}

/// Puts the far sea into the game's pictures.
///
/// @param scene   The scene.
/// @param map     The sea.
/// @param camera  How the scene is seen.
/// @return True if it is in them.
static bool put_distance(const uint8_t* scene, const WSModSeaMap* map, WSModFarConstants* camera) {
    const uint8_t* look = wsmod_pointer_at(scene + SCENE_SEA_LOOK);
    const int32_t first_column = (map->middle.column - WSMOD_SEA_SQUARES - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M;
    const int32_t first_row = (map->middle.row - WSMOD_SEA_SQUARES - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M;
    WSModSeaPlace place = {
            .first_cell = {(float)first_column - camera->middle[0], (float)first_row - camera->middle[2]},
            .kind = look ? wsmod_number_at(look, LOOK_KIND) : 0,
        };
    memcpy(place.shares_place, wsmod_sea_squares_waves()->place, sizeof place.shares_place);
    return wsmod_sea_squares_ours_is_last(scene) && wsmod_sea_drawing_put_distance(camera, &place);
}

/// Says once whether it worked.
///
/// @param drawn  It did.
static void say(const bool drawn) {
    static bool said[2];
    if (!said[drawn]) {
        said[drawn] = true;
        wsmod_log("distance_render: %s", drawn
                                             ? "the sea goes on behind the view distance"
                                             : "the sea could not be drawn behind the view distance in a picture");
    }
}

/// Replacement for FUN_140363090 (see DrawWater): the game's with our square at the end of the scene's list, then the
/// far sea.
///
/// @param scene  The scene.
/// @return What the game's function returns.
static uint64_t draw_distance_detour(uint8_t* scene) {
    if (!g_on || scene != wsmod_world_scene()) {
        return g_real_draw_distance(scene);
    }
    g_drawn = nullptr;
    WSModFarConstants camera = {};
    wsmod_far_camera(scene, &camera);
    WSModSeaMap* map = wsmod_land_ground_sea();
    const bool settled = settle(map, camera.middle);
    if (settled) {
        wsmod_sea_drawing_set_cells(map);
    }
    if (!shows(scene, map, &camera) || !wsmod_sea_squares_choose(scene, camera.middle)) {
        return g_real_draw_distance(scene);
    }
    update_shares(map, settled);
    wsmod_sea_squares_add();
    const uint64_t result = g_real_draw_distance(scene);
    wsmod_sea_squares_take_back();
    g_drawn = put_distance(scene, map, &camera) ? scene : nullptr;
    say(g_drawn != nullptr);
    return result;
}

/// Replacement for FUN_1403638c0 (see DrawWater): the game's, then the waves of the far sea.
///
/// @param scene  The scene.
/// @return What the game's function returns.
static uint64_t draw_surface_detour(uint8_t* scene) {
    const uint64_t result = g_real_draw_surface(scene);
    if (g_drawn && g_drawn == scene && wsmod_sea_squares_ours_is_last(scene)) {
        wsmod_sea_drawing_surface(wsmod_sea_squares_waves()->kinds > WSMOD_NO_WAVES);
    }
    return result;
}

/// Checks the game's code, then hooks it. The surface first: without it the distance is not to be put down either.
bool wsmod_far_sea_install() {
    if (!wsmod_game_image_matches_pattern(DRAW_DISTANCE_RVA, DRAW_DISTANCE_START) ||
        !wsmod_game_image_matches_pattern(DRAW_SURFACE_RVA, DRAW_SURFACE_START)) {
        wsmod_log("distance_render: the sea's code is not the build this knows: it ends at the view distance");
        return false;
    }
    if (!wsmod_hook_install(DRAW_SURFACE_RVA, (void*)draw_surface_detour, (void**)&g_real_draw_surface) ||
        !wsmod_hook_install(DRAW_DISTANCE_RVA, (void*)draw_distance_detour, (void**)&g_real_draw_distance)) {
        wsmod_log("distance_render: could not hook the sea: it ends at the view distance");
        return false;
    }
    return true;
}

/// What it is drawn with.
bool wsmod_far_sea_init(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_made = wsmod_sea_drawing_init(device, immediate);
    return g_made;
}

/// From the next picture on.
void wsmod_far_sea_set(const bool on) {
    g_on = on && g_made && g_real_draw_distance;
    g_drawn = nullptr;
}

/// Of the picture being drawn.
ID3D11ShaderResourceView* wsmod_far_sea_distance() {
    return g_drawn ? wsmod_sea_drawing_distance() : nullptr;
}

/// Near and far: the near sea hides the bed as well.
void wsmod_far_sea_put_in_land() {
    if (g_drawn) {
        wsmod_sea_drawing_put_in_land();
    }
}

/// A pass over the whole screen, of which the graphics card leaves out all that does not have our marks.
void wsmod_far_sea_unmark(ID3D11ShaderResourceView* land_depth) {
    if (g_drawn) {
        wsmod_sea_drawing_unmark(land_depth);
    }
}
