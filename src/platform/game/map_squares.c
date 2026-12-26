// map_squares.c - see map_squares.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "map_squares.h"

#include "game_file.h"
#include "image.h"
#include "world.h"

#include "../log.h"
#include "../memory.h"

#include <math.h>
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

/// How many threads help at any time with what is left for later, besides the one that reads the squares.
static constexpr uint32_t USUAL_HELPERS = 2;
/// The others go on for so long after they were last told to hurry: a frame of a loading screen can take a second.
static constexpr uint64_t HURRY_MS = 2000;

/// Where a place stands.
typedef enum {
    PLACE_EMPTY, ///< No square, and none to come.
    PLACE_WANTED, ///< The thread is to read its square.
    PLACE_READING,
    PLACE_READ, ///< It is to be handed out.
    PLACE_THERE,
} PlaceState;

/// A place for a square.
typedef struct {
    PlaceState state;
    WSModSquare square;
    void* made[WSMOD_MOST_SQUARE_READERS]; ///< In PLACE_READ: what each reader made of it.
} Place;

// set during startup, and the second at the first update, before there is a thread
static const WSModSquareReader* g_readers[WSMOD_MOST_SQUARE_READERS];
static bool g_reading[WSMOD_MOST_SQUARE_READERS]; ///< Which of them could start.
static size_t g_reader_count;
static uint32_t g_helpers = USUAL_HELPERS;

static SRWLOCK g_more_lock = SRWLOCK_INIT; ///< Of the two below, by which the helpers learn of more to do.
static CONDITION_VARIABLE g_more = CONDITION_VARIABLE_INIT;
static uint32_t g_more_count; ///< Counts how often there was more.
static volatile LONG64 g_hurried_ms = -(LONG64)HURRY_MS; ///< When that was last told; before any time: never.
static HANDLE g_wake; ///< Set when a place is wanted or there is more; the thread that reads waits for it.

static SRWLOCK g_lock = SRWLOCK_INIT; ///< Of the six below, which both threads use.
static Place g_places[WSMOD_SQUARES];
static uint16_t g_folder[WSMOD_SQUARE_NAME_MAX];
static uint16_t g_name[WSMOD_SQUARE_NAME_MAX];
static WSModSquare g_middle; ///< The square the camera is in.
static bool g_paused; ///< Nothing is to be read.
static uint32_t g_map_count; ///< Counts the maps: what was begun for the last one is dropped.

// only the thread that renders uses these
static WSModSquare g_first = {.column = INT32_MIN}; ///< Of the squares around, as last seen.
static uint64_t g_next_map_ms; ///< When the map is looked at again.
static WSModSquaresThere g_there;
static bool g_started;

/// Keeps it, during startup.
bool wsmod_map_squares_read_for(const WSModSquareReader* reader) {
    if (g_reader_count == WSMOD_MOST_SQUARE_READERS) {
        wsmod_log("game/map_squares: too many read the squares of land");
        return false;
    }
    g_readers[g_reader_count] = reader;
    g_reader_count++;
    return true;
}

/// Drops what the readers made of a square.
///
/// @param made  It; empty after.
static void drop_all(void* made[WSMOD_MOST_SQUARE_READERS]) {
    for (size_t i = 0; i < g_reader_count; i++) {
        if (made[i]) {
            g_readers[i]->drop(made[i]);
            made[i] = nullptr;
        }
    }
}

/// Reads a square for all readers.
///
/// @param name    Its file.
/// @param square  Which it is.
/// @param made    Receives what each made of it.
/// @return False if there is no such file.
static bool read_square(const uint16_t* name, const WSModSquare square, void* made[WSMOD_MOST_SQUARE_READERS]) {
    const WSModGameFile file = wsmod_game_file_open(name);
    const bool read = file.bytes != nullptr;
    for (size_t i = 0; i < g_reader_count && read; i++) {
        made[i] = g_reading[i] ? g_readers[i]->read(file.bytes, file.size, square) : nullptr;
    }
    wsmod_game_file_close(&file);
    return read;
}

/// Has the readers go on with what they left for later.
///
/// @return False if none had anything to do.
static bool read_more() {
    bool any = false;
    for (size_t i = 0; i < g_reader_count && !any; i++) {
        any = g_reading[i] && g_readers[i]->read_more && g_readers[i]->read_more();
    }
    return any;
}

/// Has the readers rest.
static void rest() {
    for (size_t i = 0; i < g_reader_count; i++) {
        if (g_reading[i] && g_readers[i]->rest) {
            g_readers[i]->rest();
        }
    }
}

/// Counted, so that a helper that is about to wait does not miss it. The thread that reads helps too when no square
/// waits.
void wsmod_map_squares_more() {
    AcquireSRWLockExclusive(&g_more_lock);
    g_more_count++;
    ReleaseSRWLockExclusive(&g_more_lock);
    WakeAllConditionVariable(&g_more);
    SetEvent(g_wake);
}

/// Kept until the threads are started.
void wsmod_map_squares_threads(const uint32_t threads) {
    g_helpers = threads > USUAL_HELPERS + 1 ? threads - 1 : USUAL_HELPERS;
}

/// Whether all threads are to help.
///
/// @return True if so.
static bool is_hurried() {
    const LONG64 last = InterlockedCompareExchange64(&g_hurried_ms, 0, 0);
    return (LONG64)GetTickCount64() - last < (LONG64)HURRY_MS;
}

/// Wakes those that did not help until now: they may have slept through what there is to do.
void wsmod_map_squares_hurry() {
    const bool was = is_hurried();
    InterlockedExchange64(&g_hurried_ms, (LONG64)GetTickCount64());
    if (!was && g_wake) {
        wsmod_map_squares_more();
    }
}

/// A thread that helps with what the readers left for later. Nothing waits for it, and it ends with the game.
///
/// @param number  Which it is, from 0.
/// @return Never.
static DWORD WINAPI help_loop(void* number) {
    const bool always = (uintptr_t)number < USUAL_HELPERS;
    uint32_t seen = 0;
    for (;;) {
        while ((always || is_hurried()) && read_more()) {
        }
        AcquireSRWLockExclusive(&g_more_lock);
        while (g_more_count == seen) {
            SleepConditionVariableSRW(&g_more, &g_more_lock, INFINITE, 0);
        }
        seen = g_more_count;
        ReleaseSRWLockExclusive(&g_more_lock);
    }
    return 0;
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
            if (!read_more()) {
                rest();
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

        void* made[WSMOD_MOST_SQUARE_READERS] = {};
        const bool read = named && read_square(name, wanted, made);

        AcquireSRWLockExclusive(&g_lock);
        const bool still = place->state == PLACE_READING && g_map_count == map_count &&
            place->square.column == wanted.column && place->square.row == wanted.row;
        if (still) {
            memcpy(place->made, made, sizeof place->made);
            memset(made, 0, sizeof made);
            place->state = read ? PLACE_READ : PLACE_EMPTY;
        }
        ReleaseSRWLockExclusive(&g_lock);
        drop_all(made); // the place has gone to another square meanwhile
    }
    return 0;
}

/// Hands out a square that was read. The lock is not held: only this thread takes a place on from PLACE_READ.
static void put_square() {
    void* made[WSMOD_MOST_SQUARE_READERS] = {};
    size_t number = 0;
    AcquireSRWLockExclusive(&g_lock);
    while (number < WSMOD_SQUARES && g_places[number].state != PLACE_READ) {
        number++;
    }
    if (number < WSMOD_SQUARES) {
        memcpy(made, g_places[number].made, sizeof made);
        memset(g_places[number].made, 0, sizeof made);
        g_places[number].state = PLACE_THERE;
    }
    ReleaseSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < g_reader_count; i++) {
        if (made[i]) {
            g_readers[i]->put(number, g_places[number].square, made[i]);
        }
    }
}

/// Starts a thread, behind the game's in priority.
///
/// @param loop    What it runs.
/// @param number  Handed to it.
/// @return False if it cannot be.
static bool start_thread(const LPTHREAD_START_ROUTINE loop, const uint32_t number) {
    const HANDLE thread = CreateThread(nullptr, 0, loop, (void*)(uintptr_t)number, 0, nullptr);
    if (!thread) {
        return false;
    }
    SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
    CloseHandle(thread);
    return true;
}

/// Starts the readers, then the thread and its helpers. Without these it does all itself.
///
/// @param context  The game's immediate context.
/// @return False if there is no reader or it cannot be (logged).
static bool start(ID3D11DeviceContext* context) {
    bool any = false;
    for (size_t i = 0; i < g_reader_count; i++) {
        g_reading[i] = g_readers[i]->start(context);
        any = any || g_reading[i];
    }
    if (!any) {
        return false;
    }
    g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_wake || !start_thread(read_loop, 0)) {
        wsmod_log("game/map_squares: could not start the thread that reads the land: none is read");
        return false;
    }
    for (uint32_t i = 0; i < g_helpers; i++) {
        (void)start_thread(help_loop, i);
    }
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
        for (size_t k = 0; k < g_reader_count; k++) {
            if (g_reading[k]) {
                g_readers[k]->clear(i);
            }
        }
        drop_all(place->made);
        place->square = square;
        place->state = g_name[0] != 0 ? PLACE_WANTED : PLACE_EMPTY;
        any = any || place->state == PLACE_WANTED;
    }
    return any;
}

/// Looks which squares are there. The lock is held.
///
/// @param camera  Where the scene is seen from.
static void look_there(const float camera[3]) {
    g_there.known = g_name[0] != 0;
    g_there.in_reach = g_there.known;
    g_there.all = g_there.known;
    g_there.map = g_map_count;
    g_there.name = g_name;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        const Place* place = &g_places[i];
        if (place->state == PLACE_THERE || place->state == PLACE_EMPTY) {
            continue; // an empty one has none to come
        }
        g_there.all = false;
        const float west = (float)(place->square.column - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M - camera[0];
        const float north = (float)(place->square.row - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M - camera[2];
        const float x = fmaxf(fmaxf(west, -(west + WSMOD_SQUARE_M)), 0.0f);
        const float z = fmaxf(fmaxf(north, -(north + WSMOD_SQUARE_M)), 0.0f);
        if (x * x + z * z < WSMOD_LAND_END_M * WSMOD_LAND_END_M) {
            g_there.in_reach = false;
        }
    }
}

/// Hands out the places anew when the camera is in another square or the map is another, and hands out what was read, a
/// square a frame. That one counts as there from the next frame on.
void wsmod_map_squares_update(ID3D11DeviceContext* context, const uint8_t* scene) {
    static bool usable;
    if (!g_started) {
        g_started = true;
        usable = start(context);
    }
    float camera[3];
    g_there.known = false;
    g_there.in_reach = false;
    g_there.all = false;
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
    look_there(camera);
    ReleaseSRWLockExclusive(&g_lock);
    put_square();
}

/// The thread finishes the square it is at, then waits.
void wsmod_map_squares_pause() {
    g_there.known = false;
    g_there.in_reach = false;
    g_there.all = false;
    AcquireSRWLockExclusive(&g_lock);
    g_paused = true;
    ReleaseSRWLockExclusive(&g_lock);
}

/// As the last update left it.
WSModSquaresThere wsmod_map_squares_there() {
    return g_there;
}
