// land_ground.c - see land_ground.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_ground.h"

#include "ground_layer.h"
#include "land_file.h"
#include "land_pictures.h"
#include "land_ranges.h"
#include "land_textures.h"

#include "../../platform/game/game_file.h"
#include "../../platform/game/map_squares.h"
#include "../../platform/log.h"

#include <stdlib.h>
#include <string.h>

/// Which ground textures a square has. As long as this is among those in use they stay in the array.
typedef struct Used {
    WSModCells cells;
    struct Used* next;
} Used;

/// A square ready to be put in.
typedef struct {
    WSModSquarePictures pictures;
    WSModLandRanges ranges;
    WSModSeaSquare sea;
    Used* used;
} Square;

static SRWLOCK g_lock = SRWLOCK_INIT; ///< Of the three below, which both threads use.
static Used* g_used;
static uint32_t g_slot_layers[WSMOD_LAYER_SLOTS]; ///< Which ground texture is in each slot; 0: none.
static WSModLayerPictures* g_fresh[WSMOD_LAYER_SLOTS]; ///< Those to be put into the array.

// only the thread that renders uses these
static bool g_made; ///< There are textures to put it into.
static WSModRangeMap g_ranges; ///< Of the squares in the textures.
static WSModSeaMap g_sea; ///< The same.
static Used* g_shown[WSMOD_SQUARES]; ///< What each of them has.

/// Asks the modules that read the game's files.
bool wsmod_land_ground_known() {
    if (!wsmod_game_file_known() || !wsmod_ground_layer_known()) {
        wsmod_log("distance_render: the code that reads the ground is not the build this knows: the far land stays the "
            "game's");
        return false;
    }
    return true;
}

/// Reads a ground texture.
///
/// @param number  Its number.
/// @return Its pictures; free them. nullptr if there is none of that number.
static WSModLayerPictures* read_layer(const uint32_t number) {
    WSModLayerPictures* layer = malloc(sizeof *layer);
    if (!layer) {
        return nullptr;
    }
    uint8_t (*full)[WSMOD_GROUND_LAYER_SIDE][4] = (void*)layer->pixels;
    if (!wsmod_ground_layer_read(number, full)) {
        free(layer);
        return nullptr;
    }
    wsmod_layer_pictures(layer);
    return layer;
}

/// Finds a slot for a ground texture that no square uses. The lock is held.
///
/// @param ours  The slots the square being read has so far.
/// @return It, or 0 if there is none.
static size_t free_slot(const bool ours[WSMOD_LAYER_SLOTS]) {
    bool taken[WSMOD_LAYER_SLOTS] = {};
    for (const Used* used = g_used; used; used = used->next) {
        const uint8_t* slots = used->cells.slots[0];
        for (size_t k = 0; k < sizeof used->cells.slots; k++) {
            taken[slots[k]] = true;
        }
    }
    size_t unused = 0;
    for (size_t slot = 1; slot < WSMOD_LAYER_SLOTS; slot++) {
        if (g_slot_layers[slot] == 0) {
            return slot;
        }
        if (unused == 0 && !taken[slot] && !ours[slot]) {
            unused = slot;
        }
    }
    return unused;
}

/// Finds a ground texture's slot; reads it if it has none.
///
/// @param number  Its number.
/// @param ours    The slots the square being read has so far; changed.
/// @return Its slot, or 0 if there is none for it.
static uint8_t slot_of(const uint32_t number, bool ours[WSMOD_LAYER_SLOTS]) {
    if (number == 0) {
        return 0;
    }
    for (size_t slot = 1; slot < WSMOD_LAYER_SLOTS; slot++) {
        if (g_slot_layers[slot] == number) {
            // only this thread changes them
            ours[slot] = true;
            return (uint8_t)slot;
        }
    }
    WSModLayerPictures* layer = read_layer(number);
    if (!layer) {
        return 0;
    }
    AcquireSRWLockExclusive(&g_lock);
    const size_t slot = free_slot(ours);
    if (slot != 0) {
        g_slot_layers[slot] = number;
        WSModLayerPictures* before = g_fresh[slot];
        g_fresh[slot] = layer;
        layer = before;
        ours[slot] = true;
    }
    ReleaseSRWLockExclusive(&g_lock);
    free(layer);
    return (uint8_t)slot;
}

/// Takes a square's ground textures out of use.
///
/// @param used  Them, or nullptr; freed.
static void let_go(Used* used) {
    if (!used) {
        return;
    }
    AcquireSRWLockExclusive(&g_lock);
    Used** link = &g_used;
    while (*link != used) {
        link = &(*link)->next;
    }
    *link = used->next;
    ReleaseSRWLockExclusive(&g_lock);
    free(used);
}

/// Reads a square (see WSModSquareReader).
///
/// @param file    Its file.
/// @param size    That one's size.
/// @param number  Which it is.
/// @return A Square, or nullptr if it has no ground.
static void* read_square(const void* file, const size_t size, [[maybe_unused]] const WSModSquare number) {
    static WSModLandGround ground; // 1.7 MB, only the thread's that reads
    if (!wsmod_land_file_read(file, size, &ground)) {
        return nullptr;
    }
    Square* square = malloc(sizeof *square);
    Used* used = calloc(1, sizeof *used);
    if (!square || !used) {
        free(square);
        free(used);
        return nullptr;
    }
    bool ours[WSMOD_LAYER_SLOTS] = {};
    for (size_t cell = 0; cell < WSMOD_LAND_CELLS * WSMOD_LAND_CELLS; cell++) {
        for (size_t i = 0; i < WSMOD_CELL_LAYERS; i++) {
            used->cells.slots[cell][i] = slot_of(ground.layers[cell][i], ours);
        }
    }
    square->used = used;
    AcquireSRWLockExclusive(&g_lock); // before the next square is read, which could take its slots
    used->next = g_used;
    g_used = used;
    ReleaseSRWLockExclusive(&g_lock);
    wsmod_land_ranges(ground.heights, &square->ranges);
    wsmod_square_pictures(&ground, &square->pictures);
    wsmod_sea_square(&ground, &square->sea);
    return square;
}

/// Gives a square back that is not put in.
///
/// @param made  The Square.
static void drop_square(void* made) {
    Square* square = made;
    let_go(square->used);
    free(square);
}

/// Puts the ground textures that were read into the array.
static void put_layers() {
    AcquireSRWLockExclusive(&g_lock);
    for (size_t slot = 1; slot < WSMOD_LAYER_SLOTS; slot++) {
        if (g_fresh[slot]) {
            wsmod_land_textures_put_layer(slot, g_fresh[slot]);
            free(g_fresh[slot]);
            g_fresh[slot] = nullptr;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}

/// Puts a square into the textures: its ground textures were all read before it, and go first.
///
/// @param place   Its place.
/// @param number  Which it is.
/// @param made    The Square.
static void put_square(const size_t place, const WSModSquare number, void* made) {
    Square* square = made;
    put_layers();
    wsmod_land_textures_put_square(place, &square->pictures, &square->used->cells);
    wsmod_range_map_put(&g_ranges, number, &square->ranges);
    wsmod_sea_map_put(&g_sea, number, &square->sea);
    g_shown[place] = square->used;
    free(square);
}

/// Takes what is in a place out of the textures.
///
/// @param place  The place.
static void clear_square(const size_t place) {
    if (g_shown[place]) {
        wsmod_land_textures_clear_square(place);
        let_go(g_shown[place]);
        g_shown[place] = nullptr;
    }
    wsmod_range_map_clear(&g_ranges, place);
    wsmod_sea_map_clear(&g_sea, place);
}

/// Makes the textures, without ground.
///
/// @param context  The game's immediate context.
/// @return False if they cannot be (logged).
static bool start(ID3D11DeviceContext* context) {
    g_made = wsmod_land_textures_make(context);
    return g_made;
}

static const WSModSquareReader READER = {
        .start = start, .read = read_square, .drop = drop_square, .put = put_square,
        .clear = clear_square,
    };

/// Of all squares.
bool wsmod_land_ground_read() {
    return wsmod_map_squares_read_for(&READER);
}

/// The squares can be there for others when there are no textures.
bool wsmod_land_ground_ready() {
    return g_made && wsmod_map_squares_there().in_reach;
}

/// Counts them.
void wsmod_land_ground_say() {
    static uint32_t said_map;
    const WSModSquaresThere there = wsmod_map_squares_there();
    if (!there.all || said_map == there.map) {
        return;
    }
    said_map = there.map;
    size_t shown = 0;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        if (g_shown[i] != nullptr) {
            shown++;
        }
    }
    size_t layers = 0;
    AcquireSRWLockExclusive(&g_lock);
    for (size_t slot = 1; slot < WSMOD_LAYER_SLOTS; slot++) {
        if (g_slot_layers[slot] != 0) {
            layers++;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    wsmod_log("distance_render: %zu of the %d squares of land around are there, of %zu kinds of ground (%ls)", shown,
              WSMOD_SQUARES, layers, (const wchar_t*)there.name);
}

/// Of the squares that are in the textures.
bool wsmod_land_ground_range(const float west, const float north, const float side, float* low, float* high) {
    return wsmod_range_map_find(&g_ranges, west, north, side, low, high);
}

/// Of the squares that are in the textures.
WSModSeaMap* wsmod_land_ground_sea() {
    return &g_sea;
}
