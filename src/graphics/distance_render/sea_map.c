// sea_map.c - see sea_map.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sea_map.h"

#include "../../utils/numbers.h"
#include "../../utils/view_sides.h"

#include <string.h>

static_assert(WSMOD_GROUND_SQUARE_M * WSMOD_LAND_CELLS == WSMOD_SQUARE_M, "a cell is a square of ground");
static_assert(WSMOD_GROUND_MIDDLE == WSMOD_MIDDLE_SQUARE * WSMOD_LAND_CELLS);
static_assert(WSMOD_LAND_CELLS == 16, "a row of cells has 16 bits");
static_assert(WSMOD_SEA_SQUARES * WSMOD_SQUARE_M > WSMOD_SEA_END_M, "else the sea ends before that");

static_assert(WSMOD_SEA_ACROSS * WSMOD_LAND_CELLS == WSMOD_SEA_CELLS_ACROSS);

/// What a cell around the player is; sea.hlsl looks for the 1. Until a square's file says so there is nothing.
typedef enum { NOTHING, SEA, GROUND } Cell;

#define ALL_CELLS (WSMOD_SEA_CELLS_ACROSS * WSMOD_SEA_CELLS_ACROSS)

/// Packs them.
void wsmod_sea_square(const WSModLandGround* ground, WSModSeaSquare* out) {
    memset(out, 0, sizeof *out);
    memcpy(out->waves, ground->waves, sizeof out->waves);
    for (size_t cell = 0; cell < WSMOD_LAND_CELLS * WSMOD_LAND_CELLS; cell++) {
        const uint16_t bit = (uint16_t)(1u << cell % WSMOD_LAND_CELLS);
        const uint32_t* layers = ground->layers[cell];
        if (ground->sea[cell]) {
            out->sea[cell / WSMOD_LAND_CELLS] |= bit;
        }
        else if (!(layers[0] | layers[1] | layers[2] | layers[3])) {
            out->nothing[cell / WSMOD_LAND_CELLS] |= bit;
        }
    }
}

/// A copy.
void wsmod_sea_map_put(WSModSeaMap* map, const WSModSquare square, const WSModSeaSquare* cells) {
    const size_t place = wsmod_square_place(square);
    map->places[place].there = true;
    map->places[place].square = square;
    map->places[place].cells = *cells;
    map->settled = false;
}

/// Its cells stay, unread.
void wsmod_sea_map_clear(WSModSeaMap* map, const size_t place) {
    map->settled = map->settled && !map->places[place].there;
    map->places[place].there = false;
}

/// The cells beside one, above, below, to the left, and to the right; at the rim the cell itself for one that is not.
///
/// @param cell    Which, counted row by row.
/// @param beside  Receives them.
static inline void cells_beside(const size_t cell, size_t beside[4]) {
    const size_t across = cell % WSMOD_SEA_CELLS_ACROSS;
    beside[0] = cell >= WSMOD_SEA_CELLS_ACROSS ? cell - WSMOD_SEA_CELLS_ACROSS : cell;
    beside[1] = cell + WSMOD_SEA_CELLS_ACROSS < ALL_CELLS ? cell + WSMOD_SEA_CELLS_ACROSS : cell;
    beside[2] = across > 0 ? cell - 1 : cell;
    beside[3] = across + 1 < WSMOD_SEA_CELLS_ACROSS ? cell + 1 : cell;
}

/// Finds which square around the player's is in a place.
///
/// @param map     The map.
/// @param middle  The player's square.
/// @param place   The place.
/// @param first   Receives its first cell, counted row by row.
/// @return False if there is none in it, or one that is not so near.
static bool find_around(const WSModSeaMap* map, const WSModSquare middle, const size_t place, size_t* first) {
    const int32_t row = map->places[place].square.row - middle.row + WSMOD_SEA_SQUARES;
    const int32_t column = map->places[place].square.column - middle.column + WSMOD_SEA_SQUARES;
    const bool row_near = row >= 0 && row < WSMOD_SEA_ACROSS;
    const bool column_near = column >= 0 && column < WSMOD_SEA_ACROSS;
    if (!map->places[place].there || !row_near || !column_near) {
        return false;
    }
    *first = ((size_t)row * WSMOD_SEA_CELLS_ACROSS + (size_t)column) * WSMOD_LAND_CELLS;
    return true;
}

/// Puts what the files say of the cells into their places.
///
/// @param map     The map.
/// @param middle  The player's square.
static void put_around(WSModSeaMap* map, const WSModSquare middle) {
    uint8_t* around = map->around[0];
    memset(around, NOTHING, sizeof map->around);
    for (size_t place = 0; place < WSMOD_SQUARES; place++) {
        const WSModSeaSquare* cells = &map->places[place].cells;
        size_t first;
        if (!find_around(map, middle, place, &first)) {
            continue;
        }
        for (size_t row = 0; row < WSMOD_LAND_CELLS; row++) {
            uint8_t* to = around + first + row * WSMOD_SEA_CELLS_ACROSS;
            for (size_t column = 0; column < WSMOD_LAND_CELLS; column++) {
                const bool sea = cells->sea[row] >> column & 1;
                const bool nothing = cells->nothing[row] >> column & 1;
                to[column] = GROUND;
                if (sea) {
                    to[column] = SEA;
                }
                else if (nothing) {
                    to[column] = NOTHING;
                }
            }
        }
    }
}

/// Works out which cells around the player's square have the sea: those that do by its file, and from each on those
/// beside it that have nothing, and so on.
///
/// @param map     The map.
/// @param middle  The player's square.
static void settle(WSModSeaMap* map, const WSModSquare middle) {
    static uint16_t reached[ALL_CELLS]; // 113 KB, only the thread's that renders
    static_assert(ALL_CELLS <= UINT16_MAX, "a cell's number has 16 bits");
    put_around(map, middle);
    memset(map->any, 0, sizeof map->any);
    uint8_t* cells = map->around[0];
    size_t count = 0;
    for (size_t cell = 0; cell < ALL_CELLS; cell++) {
        if (cells[cell] != SEA) {
            continue;
        }
        map->any[cell / WSMOD_SEA_CELLS_ACROSS / WSMOD_LAND_CELLS][cell % WSMOD_SEA_CELLS_ACROSS / WSMOD_LAND_CELLS] =
            true;
        size_t beside[4];
        cells_beside(cell, beside);
        // most have the sea all around, and nothing to go on to
        if (cells[beside[0]] == NOTHING || cells[beside[1]] == NOTHING || cells[beside[2]] == NOTHING ||
            cells[beside[3]] == NOTHING) {
            reached[count] = (uint16_t)cell;
            count++;
        }
    }
    for (size_t i = 0; i < count; i++) {
        // each cell gets here once at most: when it is the sea's
        const size_t cell = reached[i];
        const size_t across = cell % WSMOD_SEA_CELLS_ACROSS;
        map->any[cell / WSMOD_SEA_CELLS_ACROSS / WSMOD_LAND_CELLS][across / WSMOD_LAND_CELLS] = true;
        size_t beside[4];
        cells_beside(cell, beside);
        for (size_t k = 0; k < 4; k++) {
            if (cells[beside[k]] == NOTHING) {
                cells[beside[k]] = SEA;
                reached[count] = (uint16_t)beside[k];
                count++;
            }
        }
    }
    map->middle = middle;
    map->settled = true;
}

/// Only when a square came or went, or the player is in another.
bool wsmod_sea_map_settle(WSModSeaMap* map, const float x, const float z) {
    const WSModSquare middle = wsmod_square_at(x, z);
    if (map->settled && wsmod_square_same(map->middle, middle)) {
        return false;
    }
    settle(map, middle);
    return true;
}

/// By its square.
const WSModCellWaves* wsmod_sea_waves_at(const WSModSeaMap* map, const int32_t column, const int32_t row) {
    if (column < 0 || row < 0) {
        return nullptr;
    }
    const WSModSquare square = {.column = column / WSMOD_LAND_CELLS, .row = row / WSMOD_LAND_CELLS};
    const size_t place = wsmod_square_place(square);
    if (!map->places[place].there || !wsmod_square_same(map->places[place].square, square)) {
        return nullptr;
    }
    const size_t cell = (size_t)(row % WSMOD_LAND_CELLS * WSMOD_LAND_CELLS + column % WSMOD_LAND_CELLS);
    const WSModCellWaves* waves = &map->places[place].cells.waves[cell];
    return waves->kinds[0] | waves->kinds[1] | waves->kinds[2] | waves->kinds[3] ? waves : nullptr;
}

/// Which of the four kinds that are drawn each kind of a cell goes to.
///
/// @param of     The cell's kinds.
/// @param kinds  The four.
/// @param to     Receives them: that of the same number, or what has its place among the four, or if that is 0 the last
///               that is not.
static void match_kinds(const uint32_t of[WSMOD_CELL_WAVES], const uint32_t kinds[WSMOD_CELL_WAVES],
                        size_t to[WSMOD_CELL_WAVES]) {
    size_t last = 0;
    for (size_t i = 0; i < WSMOD_CELL_WAVES; i++) {
        last = kinds[i] != 0 ? i : last;
    }
    for (size_t i = 0; i < WSMOD_CELL_WAVES; i++) {
        to[i] = kinds[i] != 0 ? i : last;
        for (size_t k = 0; k < WSMOD_CELL_WAVES; k++) {
            to[i] = of[i] != 0 && kinds[k] == of[i] ? k : to[i];
        }
    }
}

/// How much a cell has of each of the four kinds that are drawn.
///
/// @param waves  Its waves.
/// @param to     Where each of its kinds goes (match_kinds).
/// @param out    Receives how much of the first three there is, and 255.
static void share_out(const WSModCellWaves* waves, const size_t to[WSMOD_CELL_WAVES], uint8_t out[4]) {
    uint32_t shares[WSMOD_CELL_WAVES] = {};
    for (size_t i = 0; i < WSMOD_CELL_WAVES; i++) {
        shares[to[i]] += waves->shares[i];
    }
    for (size_t i = 0; i < 3; i++) {
        out[i] = (uint8_t)(shares[i] < 255 ? shares[i] : 255);
    }
    out[3] = 255;
}

/// Puts the shares of the cells that have waves into their places.
///
/// @param map    The map.
/// @param kinds  The four that are drawn.
/// @param cells  Receives them; the last number says that a cell has some.
/// @return False if none has.
static bool put_shares(const WSModSeaMap* map, const uint32_t kinds[WSMOD_CELL_WAVES], uint8_t (*cells)[4]) {
    uint32_t of[WSMOD_CELL_WAVES] = {}; // those matched last: most cells beside each other have the same
    size_t to[WSMOD_CELL_WAVES] = {};
    bool any = false;
    for (size_t place = 0; place < WSMOD_SQUARES; place++) {
        size_t first;
        if (!find_around(map, map->middle, place, &first)) {
            continue;
        }
        for (size_t cell = 0; cell < WSMOD_LAND_CELLS * WSMOD_LAND_CELLS; cell++) {
            const WSModCellWaves* waves = &map->places[place].cells.waves[cell];
            if (!(waves->kinds[0] | waves->kinds[1] | waves->kinds[2] | waves->kinds[3])) {
                continue;
            }
            if (memcmp(of, waves->kinds, sizeof of) != 0) {
                memcpy(of, waves->kinds, sizeof of);
                match_kinds(of, kinds, to);
            }
            const size_t row = cell / WSMOD_LAND_CELLS;
            share_out(waves, to, cells[first + row * WSMOD_SEA_CELLS_ACROSS + cell % WSMOD_LAND_CELLS]);
            any = true;
        }
    }
    return any;
}

/// From the cells that have waves on to those beside them, and so on.
void wsmod_sea_shares(const WSModSeaMap* map, const uint32_t kinds[WSMOD_CELL_WAVES], WSModSeaShares out) {
    static uint16_t reached[ALL_CELLS]; // 113 KB, only the thread's that renders
    uint8_t (*cells)[4] = out[0];
    memset(out, 0, sizeof(WSModSeaShares));
    if (!put_shares(map, kinds, cells)) {
        for (size_t i = 0; i < ALL_CELLS; i++) {
            cells[i][3] = 255;
        }
        return;
    }
    size_t count = 0;
    for (size_t i = 0; i < ALL_CELLS; i++) {
        size_t beside[4];
        cells_beside(i, beside);
        const bool at_edge = cells[beside[0]][3] == 0 || cells[beside[1]][3] == 0 || cells[beside[2]][3] == 0 ||
            cells[beside[3]][3] == 0;
        if (cells[i][3] != 0 && at_edge) {
            reached[count] = (uint16_t)i;
            count++;
        }
    }
    for (size_t i = 0; i < count; i++) {
        size_t beside[4];
        cells_beside(reached[i], beside);
        for (size_t k = 0; k < 4; k++) {
            if (cells[beside[k]][3] == 0) {
                memcpy(cells[beside[k]], cells[reached[i]], 4);
                reached[count] = (uint16_t)beside[k];
                count++;
            }
        }
    }
}

/// Square by square.
bool wsmod_sea_shows(const WSModSeaMap* map, const WSModSeaView* view) {
    WSModViewSides sides;
    wsmod_view_sides(view->to_clip, &sides);
    const float up = WSMOD_SEA_LEVEL_M - view->middle[1];
    for (int32_t i = 0; i < WSMOD_SEA_ACROSS * WSMOD_SEA_ACROSS; i++) {
        if (!map->any[i / WSMOD_SEA_ACROSS][i % WSMOD_SEA_ACROSS]) {
            continue;
        }
        const int32_t row = map->middle.row + i / WSMOD_SEA_ACROSS - WSMOD_SEA_SQUARES;
        const int32_t column = map->middle.column + i % WSMOD_SEA_ACROSS - WSMOD_SEA_SQUARES;
        const float at_x = (float)((column - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M);
        const float at_z = (float)((row - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M);
        const float west = at_x - view->middle[0];
        const float north = at_z - view->middle[2];
        const float x = wsmod_larger(wsmod_larger(west, -(west + WSMOD_SQUARE_M)), 0.0f); // of its nearest point
        const float z = wsmod_larger(wsmod_larger(north, -(north + WSMOD_SQUARE_M)), 0.0f);
        const float min[3] = {west, up, north};
        const float max[3] = {west + WSMOD_SQUARE_M, up, north + WSMOD_SQUARE_M};
        const float world_min[3] = {at_x, WSMOD_SEA_LEVEL_M, at_z};
        const float world_max[3] = {at_x + WSMOD_SQUARE_M, WSMOD_SEA_LEVEL_M, at_z + WSMOD_SQUARE_M};
        if (x * x + z * z < WSMOD_SEA_END_M * WSMOD_SEA_END_M && !wsmod_view_box_outside(&sides, min, max) &&
            !view->hidden(view->scene, world_min, world_max)) {
            return true;
        }
    }
    return false;
}
