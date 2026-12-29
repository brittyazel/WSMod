// test_sea_map.c - host unit tests of `distance_render`'s `sea_map`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/sea_map.h"

#include <string.h>

/// The player's square, and where in the world the player is: in the middle of it.
static constexpr WSModSquare MIDDLE = {.column = 60, .row = 50};
static constexpr float AT[3] = {(60 - 64) * 512.0f + 256.0f, -980.0f, (50 - 64) * 512.0f + 256.0f};
/// The first cell of that square among those around it.
static constexpr size_t FIRST = 7 * 16;

static WSModSeaMap g_map;
static size_t g_nothing; ///< Which cell of a square put in has nothing.
static WSModCellWaves g_waves; ///< Those of the first cell of a square put in; the others have none.

/// Starts with no squares.
static void begin() {
    memset(&g_map, 0, sizeof g_map);
    g_nothing = SIZE_MAX;
    memset(&g_waves, 0, sizeof g_waves);
}

/// Puts a square in whose first cells, row by row, have the sea; the others have ground.
///
/// @param column  Its column.
/// @param row     Its row.
/// @param cells   How many.
static void put(const int32_t column, const int32_t row, const size_t cells) {
    static WSModLandGround ground; // 1.7 MB
    for (size_t i = 0; i < WSMOD_LAND_CELLS * WSMOD_LAND_CELLS; i++) {
        ground.sea[i] = i < cells;
        ground.layers[i][3] = i < cells || i == g_nothing ? 0 : 7;
    }
    ground.waves[0] = g_waves;
    const WSModSquare square = {.column = column, .row = row};
    WSModSeaSquare packed;
    wsmod_sea_square(&ground, &packed);
    wsmod_sea_map_put(&g_map, square, &packed);
}

/// Puts squares of ground around the player's.
static void put_ground_around() {
    for (int32_t i = 0; i < 9; i++) {
        if (i != 4) {
            put(59 + i % 3, 49 + i / 3, 0);
        }
    }
}

/// Works the cells out and counts those of the sea.
///
/// @return How many there are.
static size_t count() {
    (void)wsmod_sea_map_settle(&g_map, AT[0], AT[2]);
    size_t cells = 0;
    for (size_t i = 0; i < sizeof g_map.around; i++) {
        if (g_map.around[i / WSMOD_SEA_CELLS_ACROSS][i % WSMOD_SEA_CELLS_ACROSS] == 1) {
            cells++;
        }
    }
    return cells;
}

/// Without squares there is no sea, nor with squares that have none: a map's edge is not the sea's.
static void test_none() {
    begin();
    CHECK(count() == 0);
    put(60, 50, 0);
    CHECK(count() == 0);
}

/// The cells of one square that has ground all around, and what it has nothing in only beside its sea.
static void test_shore() {
    begin();
    put_ground_around();
    put(60, 50, 18);
    CHECK(count() == 18);
    CHECK(g_map.around[FIRST][FIRST] == 1 && g_map.around[FIRST][FIRST + 15] == 1);
    CHECK(g_map.around[FIRST + 1][FIRST + 1] == 1 && g_map.around[FIRST + 1][FIRST + 2] != 1);
    g_nothing = 3 * 16;
    put(60, 50, 18);
    CHECK(count() == 18);
    g_nothing = 2 * 16;
    put(60, 50, 18);
    CHECK(count() == 19 && g_map.around[FIRST + 2][FIRST] == 1);
    wsmod_sea_map_clear(&g_map, wsmod_square_place(MIDDLE));
    CHECK(count() == 0);
}

/// From the sea on it goes on where the map has no square, all the way around, but not over land.
static void test_past_the_edge() {
    begin();
    put(60, 50, 1);
    put(61, 50, 0);
    CHECK(count() == 240 * 240 - 255 - 256);
    CHECK(g_map.around[0][0] == 1 && g_map.around[239][239] == 1 && g_map.around[FIRST][FIRST + 16] != 1);
}

/// They are worked out anew only when something changed, and lie around the player's square.
static void test_settle() {
    begin();
    put_ground_around();
    put(60, 50, 3);
    CHECK(wsmod_sea_map_settle(&g_map, AT[0], AT[2]));
    CHECK(!wsmod_sea_map_settle(&g_map, AT[0] + 200.0f, AT[2] - 200.0f));
    CHECK(wsmod_sea_map_settle(&g_map, AT[0] + 512.0f, AT[2]));
    CHECK(g_map.middle.column == 61 && g_map.middle.row == 50);
    CHECK(g_map.around[FIRST][FIRST - 16] == 1 && g_map.around[FIRST][FIRST] != 1);
    put(60, 50, 4);
    CHECK(wsmod_sea_map_settle(&g_map, AT[0] + 512.0f, AT[2]));
}

static WSModSeaShares g_shares;

/// Whether a cell has so much of the first three kinds.
///
/// @param row     The cell's row, among those around.
/// @param column  Its column.
/// @param first   How much of the first.
/// @param second  Of the second.
/// @param third   Of the third.
/// @return True if so.
static bool has(const size_t row, const size_t column, const uint8_t first, const uint8_t second, const uint8_t third) {
    const uint8_t* cell = g_shares[row][column];
    return cell[0] == first && cell[1] == second && cell[2] == third && cell[3] == 255;
}

/// How much there is of each kind: by its number, whatever place that has in the cell; of one that is not drawn by its
/// place, or for the last. A cell without waves has those of the nearest with some.
static void test_shares() {
    static constexpr uint32_t FOUR[4] = {80, 139, 140, 143};
    static constexpr uint32_t THREE[4] = {80, 0, 140, 0};
    begin();
    CHECK(!wsmod_sea_waves_at(&g_map, 60 * 16, 50 * 16) && !wsmod_sea_waves_at(&g_map, -1, 5));
    const WSModCellWaves west = {.kinds = {80, 0, 0, 140}, .shares = {60, 0, 0, 195}};
    const WSModCellWaves east = {.kinds = {80, 142, 140, 143}, .shares = {10, 20, 30, 195}};
    g_waves = west;
    put(58, 50, 256);
    g_waves = east;
    put(62, 50, 256);
    (void)wsmod_sea_map_settle(&g_map, AT[0], AT[2]);
    const WSModCellWaves* found = wsmod_sea_waves_at(&g_map, 62 * 16, 50 * 16);
    CHECK(found && memcmp(found, &east, sizeof east) == 0);
    CHECK(!wsmod_sea_waves_at(&g_map, 62 * 16 + 1, 50 * 16) && !wsmod_sea_waves_at(&g_map, 72 * 16, 50 * 16));
    wsmod_sea_shares(&g_map, FOUR, g_shares);
    CHECK(has(FIRST, FIRST - 32, 60, 0, 195)); // its fourth is the third here
    CHECK(has(FIRST, FIRST + 32, 10, 20, 30)); // 142 is not drawn: for it the one in its place
    CHECK(has(0, 0, 60, 0, 195) && has(239, 0, 60, 0, 195) && has(0, 239, 10, 20, 30));
    CHECK(has(FIRST, FIRST - 2, 60, 0, 195) && has(FIRST, FIRST + 2, 10, 20, 30));
    wsmod_sea_shares(&g_map, THREE, g_shares);
    CHECK(has(FIRST, FIRST + 32, 10, 0, 245)); // what has no place goes to the last that is drawn
    begin();
    put(60, 50, 256);
    (void)wsmod_sea_map_settle(&g_map, AT[0], AT[2]);
    wsmod_sea_shares(&g_map, FOUR, g_shares);
    CHECK(has(FIRST, FIRST, 0, 0, 0) && has(239, 239, 0, 0, 0));
}

static bool g_all_hidden;

/// What is hidden: nothing, or everything.
///
/// @param scene    Unused.
/// @param min      The box; it has to be a square's, at the sea's level.
/// @param max      The same.
/// @return g_all_hidden.
static bool hidden([[maybe_unused]] const uint8_t* scene, const float min[3], const float max[3]) {
    CHECK(min[1] == -1000.0f && max[1] == -1000.0f && max[0] - min[0] == 512.0f && max[2] - min[2] == 512.0f);
    return g_all_hidden;
}

/// Whether the sea shows to a camera at the player that looks down on everything around, but for what lies to the west
/// of a line.
///
/// @param west  How far to the west of the player that line is, in meters.
/// @return True if so.
static bool shows(const float west) {
    WSModSeaView view = {
            .to_clip = {{1.0f, 0, 0, west - 1.0e5f}, {0, 0, 1.0f, 0}, {0, 0, 0, 0.5f}, {0, 0, 0, 1.0e5f}},
            .hidden = hidden,
        };
    memcpy(view.middle, AT, sizeof AT);
    (void)count();
    return wsmod_sea_shows(&g_map, &view);
}

/// Only what is in the picture and not hidden.
static void test_shows() {
    begin();
    put_ground_around();
    CHECK(!shows(1.0e5f));
    put(60, 50, 1);
    CHECK(shows(1.0e5f) && shows(0.0f));
    CHECK(!shows(-300.0f));
    g_all_hidden = true;
    CHECK(!shows(1.0e5f));
    g_all_hidden = false;
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_none();
    test_shore();
    test_past_the_edge();
    test_settle();
    test_shares();
    test_shows();
    return check_report();
}
