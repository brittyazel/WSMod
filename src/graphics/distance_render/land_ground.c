// land_ground.c - see land_ground.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_ground.h"

#include "far_trees.h"
#include "ground_layer.h"
#include "land_file.h"
#include "land_pictures.h"
#include "land_ranges.h"
#include "land_squares.h"
#include "land_textures.h"

#include "../../platform/game/game_file.h"
#include "../../platform/game/image.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/// Where a scene has the map its far land is from, and that its folder and name. The map's class, by its table.
static constexpr size_t SCENE_FAR_MAP = 0x20;
static constexpr uint32_t MAP_CLASS_RVA = 0xb62d20;
static constexpr size_t MAP_FOLDER = 0x10;
static constexpr size_t MAP_NAME = 0x218;

/// The world reaches no further than this from its middle, in metres.
static constexpr float MOST_M = (float)WSMOD_MIDDLE_SQUARE * WSMOD_SQUARE_M;
/// How often it is looked whether the map is another, in milliseconds.
static constexpr uint64_t MAP_INTERVAL_MS = 100;

/// A square ready to be put in.
typedef struct {
    WSModSquarePictures pictures;
    WSModLandRanges ranges;
    WSModTreeSquare trees;
} Square;

/// Gives a square that was read back.
///
/// @param square  It, or nullptr.
static void free_square(Square* square) {
    if (square) {
        wsmod_far_trees_free(&square->trees);
        free(square);
    }
}

/// Where a place in the textures stands.
typedef enum {
    PLACE_EMPTY, ///< No ground, and none to come.
    PLACE_WANTED, ///< No ground; the thread is to read its square.
    PLACE_READING,
    PLACE_READ, ///< The square is to be put into the textures.
    PLACE_SHOWN,
} PlaceState;

/// A place in the textures.
typedef struct {
    PlaceState state;
    WSModSquare square;
    WSModCells cells; ///< From PLACE_READ on: they keep the ground textures in the array.
    Square* ready; ///< In PLACE_READ.
} Place;

static SRWLOCK g_lock = SRWLOCK_INIT; ///< Of the eight below, which both threads use.
static Place g_places[WSMOD_SQUARES];
static uint16_t g_folder[WSMOD_SQUARE_NAME_MAX];
static uint16_t g_name[WSMOD_SQUARE_NAME_MAX];
static WSModSquare g_middle; ///< The square the camera is in.
static bool g_paused; ///< Nothing is to be read.
static uint32_t g_map_count; ///< Counts the maps: what was begun for the last one is dropped.
static uint32_t g_slot_layers[WSMOD_LAYER_SLOTS]; ///< Which ground texture is in each slot; 0: none.
static WSModLayerPictures* g_fresh[WSMOD_LAYER_SLOTS]; ///< Those to be put into the array.

static WSModRangeMap g_ranges; ///< Of the squares in the textures: only the thread's that renders.
static HANDLE g_wake; ///< Set when a place is wanted.
static WSModSquare g_first = {.column = INT32_MIN}; ///< Of the squares around, as last seen.
static uint64_t g_next_map_ms; ///< When the map is looked at again.
static bool g_ready;
static bool g_started;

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
    bool used[WSMOD_LAYER_SLOTS] = {};
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        if (g_places[i].state != PLACE_READ && g_places[i].state != PLACE_SHOWN) {
            continue;
        }
        const uint8_t* slots = g_places[i].cells.slots[0];
        for (size_t k = 0; k < sizeof g_places[i].cells.slots; k++) {
            used[slots[k]] = true;
        }
    }
    size_t unused = 0;
    for (size_t slot = 1; slot < WSMOD_LAYER_SLOTS; slot++) {
        if (g_slot_layers[slot] == 0) {
            return slot;
        }
        if (unused == 0 && !used[slot] && !ours[slot]) {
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
        if (g_slot_layers[slot] == number) { // only this thread changes them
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

/// Reads a square.
///
/// @param name    The square's file.
/// @param number  Which it is.
/// @param cells   Receives where its ground textures are.
/// @return It; give it to free_square. nullptr if there is none.
static Square* read_square(const uint16_t* name, const WSModSquare number, WSModCells* cells) {
    static WSModLandGround ground; // 1.7 MB, only the thread's
    const WSModGameFile file = wsmod_game_file_open(name);
    const bool read = file.bytes && wsmod_land_file_read(file.bytes, file.size, &ground);
    Square* square = read ? malloc(sizeof *square) : nullptr;
    if (square) {
        wsmod_far_trees_read(file.bytes, file.size, number, &square->trees);
    }
    wsmod_game_file_close(&file);
    if (!square) {
        return nullptr;
    }
    bool ours[WSMOD_LAYER_SLOTS] = {};
    for (size_t cell = 0; cell < WSMOD_LAND_CELLS * WSMOD_LAND_CELLS; cell++) {
        for (size_t i = 0; i < WSMOD_CELL_LAYERS; i++) {
            cells->slots[cell][i] = slot_of(ground.layers[cell][i], ours);
        }
    }
    wsmod_land_ranges(ground.heights, &square->ranges);
    wsmod_square_pictures(&ground, &square->pictures);
    return square;
}

/// Finds the wanted place whose square is nearest to the camera's. The lock is held.
///
/// @return It, or nullptr if none is wanted or nothing is to be read.
static Place* nearest_wanted() {
    if (g_paused) {
        return nullptr;
    }
    Place* nearest = nullptr;
    int32_t least = INT32_MAX;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        const int32_t columns = g_places[i].square.column - g_middle.column;
        const int32_t rows = g_places[i].square.row - g_middle.row;
        const int32_t distance = columns * columns + rows * rows;
        if (g_places[i].state == PLACE_WANTED && distance < least) {
            nearest = &g_places[i];
            least = distance;
        }
    }
    return nearest;
}

/// The thread that reads the squares. Nothing waits for it, and it ends with the game.
///
/// @param unused  Unused.
/// @return Never.
static DWORD WINAPI read_loop([[maybe_unused]] void* unused) {
    for (;;) {
        AcquireSRWLockExclusive(&g_lock);
        Place* place = nearest_wanted();
        if (!place) {
            ReleaseSRWLockExclusive(&g_lock);
            if (!wsmod_far_trees_read_textures()) {
                WaitForSingleObject(g_wake, INFINITE);
            }
            continue;
        }
        place->state = PLACE_READING;
        const WSModSquare wanted = place->square;
        const uint32_t map_count = g_map_count;
        uint16_t name[WSMOD_SQUARE_NAME_MAX];
        const bool named = wsmod_square_file_name(g_folder, g_name, wanted, name);
        ReleaseSRWLockExclusive(&g_lock);

        WSModCells cells = {};
        Square* square = named ? read_square(name, wanted, &cells) : nullptr;

        AcquireSRWLockExclusive(&g_lock);
        const bool still = place->state == PLACE_READING && g_map_count == map_count &&
            place->square.column == wanted.column && place->square.row == wanted.row;
        if (still) {
            place->ready = square;
            place->cells = cells;
            place->state = square ? PLACE_READ : PLACE_EMPTY;
            square = nullptr;
        }
        ReleaseSRWLockExclusive(&g_lock);
        free_square(square); // the place has gone to another square meanwhile
    }
    return 0;
}

/// Puts the ground textures that were read into the array. The lock is held.
static void put_layers() {
    for (size_t slot = 1; slot < WSMOD_LAYER_SLOTS; slot++) {
        if (g_fresh[slot]) {
            wsmod_land_textures_put_layer(slot, g_fresh[slot]);
            free(g_fresh[slot]);
            g_fresh[slot] = nullptr;
        }
    }
}

/// Puts a square that was read into the textures. The lock is held.
static void put_square() {
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        Place* place = &g_places[i];
        if (place->state == PLACE_READ) {
            wsmod_land_textures_put_square(i, &place->ready->pictures, &place->cells);
            wsmod_range_map_put(&g_ranges, place->square, &place->ready->ranges);
            wsmod_far_trees_put(i, &place->ready->trees);
            free_square(place->ready);
            place->ready = nullptr;
            place->state = PLACE_SHOWN;
            return;
        }
    }
}

/// Makes the textures, without ground, and starts the thread.
///
/// @param context  The game's immediate context.
/// @return False if it cannot be (logged).
static bool start(ID3D11DeviceContext* context) {
    if (!wsmod_land_textures_make(context)) {
        return false;
    }
    wsmod_far_trees_start(context); // without them there is only the land
    g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const HANDLE thread = g_wake ? CreateThread(nullptr, 0, read_loop, nullptr, 0, nullptr) : nullptr;
    if (!thread) {
        wsmod_log("distance_render: could not start the thread that reads the land: the far land stays the game's");
        return false;
    }
    SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
    CloseHandle(thread);
    return true;
}

/// Copies a text of the game's.
///
/// @param to    Receives it, with an end; empty if it cannot be read.
/// @param from  Where it is, room for WSMOD_SQUARE_NAME_MAX characters.
static void copy_text(uint16_t to[WSMOD_SQUARE_NAME_MAX], const uint64_t from) {
    if (!wsmod_memory_read(from, to, WSMOD_SQUARE_NAME_MAX * sizeof *to)) {
        to[0] = 0;
    }
    to[WSMOD_SQUARE_NAME_MAX - 1] = 0;
}

/// Looks which map the far land is from. While a world is loading not all of this need be there yet, so it is read with
/// care. The lock is held.
///
/// @param scene  The world's scene.
/// @return True if it is another one than before.
static bool map_changed(const uint8_t* scene) {
    uint64_t map = 0;
    const void* map_class = nullptr;
    if (!wsmod_memory_read((uintptr_t)scene + SCENE_FAR_MAP, &map, sizeof map) || map == 0 ||
        !wsmod_memory_read(map, &map_class, sizeof map_class)) {
        map_class = nullptr;
    }
    uint16_t folder[WSMOD_SQUARE_NAME_MAX] = {};
    uint16_t name[WSMOD_SQUARE_NAME_MAX] = {};
    if (map_class && map_class == wsmod_game_image_rva_to_ptr(MAP_CLASS_RVA, sizeof(void*))) {
        copy_text(folder, map + MAP_FOLDER);
        copy_text(name, map + MAP_NAME);
    }
    if (wcscmp((const wchar_t*)folder, (const wchar_t*)g_folder) == 0 &&
        wcscmp((const wchar_t*)name, (const wchar_t*)g_name) == 0) {
        return false;
    }
    memcpy(g_folder, folder, sizeof g_folder);
    memcpy(g_name, name, sizeof g_name);
    return true;
}

/// Gives each place whose square has changed its new one. The lock is held.
///
/// @param all  Every one has changed.
/// @return True if there is something to read.
static bool hand_out(const bool all) {
    bool any = false;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        Place* place = &g_places[i];
        const WSModSquare square = wsmod_square_in_place(i, g_first);
        if (!all && place->square.column == square.column && place->square.row == square.row) {
            continue;
        }
        if (place->state == PLACE_SHOWN) {
            wsmod_land_textures_clear_square(i);
        }
        wsmod_range_map_clear(&g_ranges, i);
        wsmod_far_trees_clear(i);
        free_square(place->ready);
        place->ready = nullptr;
        place->square = square;
        place->state = g_name[0] != 0 ? PLACE_WANTED : PLACE_EMPTY;
        any = any || place->state == PLACE_WANTED;
    }
    return any;
}

/// Logs, once a map, that all the land around is there. The lock is held.
static void say_all() {
    static uint32_t said_map;
    if (said_map == g_map_count) {
        return;
    }
    size_t shown = 0;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        if (g_places[i].state != PLACE_EMPTY && g_places[i].state != PLACE_SHOWN) {
            return;
        }
        shown += g_places[i].state == PLACE_SHOWN;
    }
    size_t layers = 0;
    for (size_t slot = 1; slot < WSMOD_LAYER_SLOTS; slot++) {
        layers += g_slot_layers[slot] != 0;
    }
    said_map = g_map_count;
    wsmod_log("distance_render: %zu of the %d squares of land around are there, of %zu kinds of ground (%ls)", shown,
              WSMOD_SQUARES, layers, (const wchar_t*)g_name);
}

/// Whether all the squares are there that land is drawn of from a place. The lock is held.
///
/// @param camera  The place.
/// @return True if so, or if a missing one has no ground.
static bool all_in_reach(const float camera[3]) {
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        const Place* place = &g_places[i];
        if (place->state == PLACE_SHOWN || place->state == PLACE_EMPTY) {
            continue;
        }
        const float west = (float)(place->square.column - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M - camera[0];
        const float north = (float)(place->square.row - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M - camera[2];
        const float x = fmaxf(fmaxf(west, -(west + WSMOD_SQUARE_M)), 0.0f);
        const float z = fmaxf(fmaxf(north, -(north + WSMOD_SQUARE_M)), 0.0f);
        if (x * x + z * z < WSMOD_LAND_END_M * WSMOD_LAND_END_M) {
            return false;
        }
    }
    return true;
}

/// Hands out the places anew when the camera is in another square or the map is another, and puts in what was read, a
/// square a frame.
void wsmod_land_ground_update(ID3D11DeviceContext* context, const uint8_t* scene) {
    static bool usable;
    if (!g_started) {
        g_started = true;
        usable = start(context);
    }
    float camera[3];
    g_ready = false;
    // while a world loads the scene need not be there yet, nor known where it is seen from: the middle of the world
    if (!usable || !scene || !wsmod_memory_read((uintptr_t)scene + WSMOD_SCENE_MIDDLE, camera, sizeof camera) ||
        (camera[0] == 0.0f && camera[2] == 0.0f) || !(fabsf(camera[0]) < MOST_M) || !(fabsf(camera[2]) < MOST_M)) {
        return;
    }
    WSModSquare first;
    wsmod_squares_around(camera[0], camera[2], &first);
    AcquireSRWLockExclusive(&g_lock);
    g_middle = wsmod_square_at(camera[0], camera[2]);
    if (g_paused) {
        g_paused = false;
        SetEvent(g_wake);
    }
    const uint64_t now_ms = GetTickCount64();
    const bool look = now_ms >= g_next_map_ms;
    if (look) {
        g_next_map_ms = now_ms + MAP_INTERVAL_MS;
    }
    const bool another_map = look && map_changed(scene);
    if (another_map) {
        g_map_count++;
    }
    if (another_map || first.column != g_first.column || first.row != g_first.row) {
        g_first = first;
        if (hand_out(another_map)) {
            SetEvent(g_wake);
        }
    }
    put_layers();
    put_square();
    g_ready = g_name[0] != 0 && all_in_reach(camera);
    say_all();
    ReleaseSRWLockExclusive(&g_lock);
    wsmod_far_trees_frame();
}

/// Of the squares that are in the textures.
bool wsmod_land_ground_range(const float west, const float north, const float side, float* low, float* high) {
    return wsmod_range_map_find(&g_ranges, west, north, side, low, high);
}

/// Of the squares that are wanted, being read or not yet in the textures; then of the trees.
bool wsmod_land_ground_loading() {
    bool loading = false;
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < WSMOD_SQUARES && !g_paused && !loading; i++) {
        const PlaceState state = g_places[i].state;
        loading = state == PLACE_WANTED || state == PLACE_READING || state == PLACE_READ;
    }
    loading = loading || (!g_paused && wsmod_far_trees_loading());
    ReleaseSRWLockExclusive(&g_lock);
    return loading;
}

/// The thread finishes the square it is at, then waits.
void wsmod_land_ground_pause() {
    g_ready = false;
    AcquireSRWLockExclusive(&g_lock);
    g_paused = true;
    ReleaseSRWLockExclusive(&g_lock);
}

/// As the last update left it.
bool wsmod_land_ground_ready() {
    return g_ready;
}
