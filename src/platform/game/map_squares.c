// map_squares.c - see map_squares.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "map_squares.h"

#include "closing.h"
#include "game_file.h"
#include "image.h"
#include "world.h"

#include "../log.h"
#include "../memory.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/// Where a scene has the map its far land is from, and that its folder and name. The map's class, by its table.
static constexpr size_t SCENE_FAR_MAP = 0x20;
static constexpr uint32_t MAP_CLASS_RVA = 0xb62d20;
static constexpr size_t MAP_FOLDER = 0x10;
static constexpr size_t MAP_NAME = 0x218;

/// The world reaches no further than this from its middle, in meters.
static constexpr float MOST_M = (float)WSMOD_MIDDLE_SQUARE * WSMOD_SQUARE_M;
/// How many squares are handed out in a frame of a loading screen, where nobody sees that it takes longer.
static constexpr int HURRIED_PUTS = 8;
/// How often it is looked whether the map is another, in milliseconds.
static constexpr uint64_t MAP_INTERVAL_MS = 100;

/// How many threads help at any time, besides those that read the squares.
static constexpr uint32_t USUAL_HELPERS = 2;
/// The others go on for so long after they were last told to hurry: a frame of a loading screen can take a second.
static constexpr uint64_t HURRY_MS = 2000;

/// How many files are open at most: those that are read, and the next ones. They have some 4 MB each.
static constexpr size_t MOST_OPEN = 8;

/// A square's file while any reader is at it.
typedef struct {
    WSModGameFile file;
    volatile LONG users; ///< The place, and each reader that is at it: the last gives it back.
} SquareFile;

/// Where a place stands.
typedef enum {
    PLACE_EMPTY, ///< No square, and none to come.
    PLACE_WANTED, ///< Its square is to be read by some reader still.
    PLACE_READ, ///< It is to be handed out.
    PLACE_THERE,
} PlaceState;

/// A place for a square.
typedef struct {
    PlaceState state;
    WSModSquare square;
    uint32_t turn; ///< Counts the squares that had the place: what was begun for the last one is dropped.
    bool opening; ///< In PLACE_WANTED: a thread is opening its file, or has.
    SquareFile* file; ///< In PLACE_WANTED: once it is open.
    bool done[WSMOD_MOST_SQUARE_READERS]; ///< In PLACE_WANTED: who has read it, or does not.
    bool again[WSMOD_MOST_SQUARE_READERS]; ///< Who has the square there already, and reads it again.
    void* made[WSMOD_MOST_SQUARE_READERS]; ///< In PLACE_WANTED and PLACE_READ: what each made of it.
} Place;

// set during startup, and the second at the first update, before there is a thread
static const WSModSquareReader* g_readers[WSMOD_MOST_SQUARE_READERS];
static bool g_reading[WSMOD_MOST_SQUARE_READERS]; ///< Which of them could start.
static size_t g_reader_count;
static uint32_t g_threads; ///< How many there are to be, if more than usual.

static SRWLOCK g_more_lock = SRWLOCK_INIT; ///< Of the two below, by which all threads learn of more to do.
static CONDITION_VARIABLE g_more = CONDITION_VARIABLE_INIT;
static uint32_t g_more_count; ///< Counts how often there was more.
static volatile LONG64 g_hurried_ms = -(LONG64)HURRY_MS; ///< When that was last told; before any time: never.

static SRWLOCK g_lock = SRWLOCK_INIT; ///< Of the five below, which all threads use, and the condition.
static CONDITION_VARIABLE g_opened = CONDITION_VARIABLE_INIT; ///< Woken when a file is open, or is none.
static Place g_places[WSMOD_SQUARES];
static uint16_t g_folder[WSMOD_SQUARE_NAME_MAX];
static uint16_t g_name[WSMOD_SQUARE_NAME_MAX];
static WSModSquare g_middle; ///< The square the camera is in.
static bool g_paused; ///< Nothing is to be read.

// only the thread that renders uses these
static uint32_t g_map_count; ///< Counts the maps.
static WSModSquare g_first = {.column = INT32_MIN}; ///< Of the squares around, as last seen.
static uint64_t g_next_map_ms; ///< When the map is looked at again.
static WSModSquaresThere g_there;
static bool g_started;

/// As the game closes: nothing more is begun, and how many threads are still at something is waited for so long.
static volatile LONG g_closing;
static volatile LONG g_at_work;
static constexpr uint32_t MOST_CLOSING_MS = 1000;

/// Whether the game is closing.
///
/// @return True once it is.
static bool is_closing() {
    return InterlockedCompareExchange(&g_closing, 0, 0) != 0;
}

/// Before a thread uses anything of the game's. Counted before it is asked, so that whoever closes sees the one or the
/// thread the other.
///
/// @return False if the game is closing: nothing may be used, and end_work is not to be called.
static bool begin_work() {
    InterlockedIncrement(&g_at_work);
    if (is_closing()) {
        InterlockedDecrement(&g_at_work);
        return false;
    }
    return true;
}

/// After it.
static void end_work() {
    InterlockedDecrement(&g_at_work);
}

/// As the game closes: has the threads begin nothing more, and waits for those that are at something, but not for long.
static void stop_all() {
    InterlockedExchange(&g_closing, 1);
    AcquireSRWLockExclusive(&g_lock);
    WakeAllConditionVariable(&g_opened);
    ReleaseSRWLockExclusive(&g_lock);
    const uint64_t begun_ms = GetTickCount64();
    while (InterlockedCompareExchange(&g_at_work, 0, 0) != 0) {
        if (GetTickCount64() - begun_ms > MOST_CLOSING_MS) {
            wsmod_log("game/map_squares: the land is still being read as the game closes");
            return;
        }
        Sleep(1);
    }
}

/// Keeps it, during startup.
bool wsmod_map_squares_read_for(const WSModSquareReader* reader) {
    if (g_reader_count == WSMOD_MOST_SQUARE_READERS) {
        wsmod_log("game/map_squares: too many read the squares of land");
        return false;
    }
    if (g_reader_count == 0) {
        (void)wsmod_closing_tell(stop_all); // else (logged): closing while the land is read can crash, as it is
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

/// Lets a file go.
///
/// @param file  It, or nullptr.
static void leave_file(SquareFile* file) {
    if (file && InterlockedDecrement(&file->users) == 0) {
        wsmod_game_file_close(&file->file);
        free(file);
    }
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

/// Counted, so that a thread that is about to wait does not miss it. Those that read help too when no square waits.
void wsmod_map_squares_more() {
    AcquireSRWLockExclusive(&g_more_lock);
    g_more_count++;
    ReleaseSRWLockExclusive(&g_more_lock);
    WakeAllConditionVariable(&g_more);
}

/// Waits until there is more to do than when it last did.
///
/// @param seen  How often there was then; receives how often there was now.
static void wait_for_more(uint32_t* seen) {
    AcquireSRWLockExclusive(&g_more_lock);
    while (g_more_count == *seen) {
        SleepConditionVariableSRW(&g_more, &g_more_lock, INFINITE, 0);
    }
    *seen = g_more_count;
    ReleaseSRWLockExclusive(&g_more_lock);
}

/// Kept until the threads are started.
void wsmod_map_squares_threads(const uint32_t threads) {
    g_threads = threads;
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
    if (!was) {
        wsmod_map_squares_more();
    }
}

/// Whether another file can be opened. The lock is held.
///
/// @return False if so many are open that some have to be read first.
static bool can_open() {
    size_t open = 0;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        if (g_places[i].state == PLACE_WANTED && g_places[i].opening) {
            open++;
        }
    }
    return open < MOST_OPEN;
}

/// Finds the wanted place whose square is nearest to the camera's. The lock is held.
///
/// @param reader  Of those this reader has not read; or g_reader_count: of those whose file nobody is opening.
/// @param open    Of those only whose file is being opened, or is open.
/// @return It, or nullptr if there is none or nothing is to be read.
static Place* nearest_wanted(const size_t reader, const bool open) {
    if (g_paused) {
        return nullptr;
    }
    Place* nearest = nullptr;
    int32_t least = INT32_MAX;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        Place* place = &g_places[i];
        const int32_t columns = place->square.column - g_middle.column;
        const int32_t rows = place->square.row - g_middle.row;
        const int32_t distance = columns * columns + rows * rows;
        const bool wanted = place->state == PLACE_WANTED &&
            (reader < g_reader_count ? !place->done[reader] : !place->opening) && (place->opening || !open);
        if (wanted && distance < least) {
            nearest = place;
            least = distance;
        }
    }
    return nearest;
}

/// Opens a place's file. The lock is held, but not while it does.
///
/// @param place  The place, whose file nobody is opening.
static void open_file(Place* place) {
    const uint32_t turn = place->turn;
    uint16_t name[WSMOD_SQUARE_NAME_MAX];
    const bool named = wsmod_square_file_name(g_folder, g_name, place->square, name);
    place->opening = true;
    ReleaseSRWLockExclusive(&g_lock);

    SquareFile* file = named ? calloc(1, sizeof *file) : nullptr;
    if (file) {
        file->users = 1;
        file->file = wsmod_game_file_open(name);
    }
    if (file && !file->file.bytes) {
        leave_file(file);
        file = nullptr;
    }

    AcquireSRWLockExclusive(&g_lock);
    if (place->turn == turn) {
        place->file = file;
        place->state = file ? PLACE_WANTED : PLACE_EMPTY;
        file = nullptr;
    }
    WakeAllConditionVariable(&g_opened);
    ReleaseSRWLockExclusive(&g_lock);
    leave_file(file); // the place has gone to another square meanwhile
    AcquireSRWLockExclusive(&g_lock);
}

/// Opens the next file that will be wanted, if not too many are open.
///
/// @return False if there was nothing to do.
static bool open_ahead() {
    AcquireSRWLockExclusive(&g_lock);
    Place* place = can_open() ? nearest_wanted(g_reader_count, false) : nullptr;
    if (place) {
        open_file(place);
    }
    ReleaseSRWLockExclusive(&g_lock);
    return place != nullptr;
}

/// A thread that opens files ahead and helps with what the readers left for later. Nothing waits for it, and it ends
/// with the game.
///
/// @param number  Which it is, from 0.
/// @return Never.
static DWORD WINAPI help_loop(void* number) {
    const bool always = (uintptr_t)number < USUAL_HELPERS;
    uint32_t seen = 0;
    for (;;) {
        while ((always || is_hurried()) && begin_work()) {
            const bool any = open_ahead() || read_more();
            end_work();
            if (!any) {
                break;
            }
        }
        wait_for_more(&seen);
    }
    return 0;
}

/// Whether a place still has the square a reader took it for, to be read. The lock is held.
///
/// @param place  The place, or nullptr.
/// @param turn   Which of the squares that had it this is.
/// @return True if so.
static bool still_wanted(const Place* place, const uint32_t turn) {
    return place && place->turn == turn && place->state == PLACE_WANTED;
}

/// Reads the nearest square that a reader has not read yet; of those whose file is open if no more can be opened. If it
/// has read all these there is another reader that has not, so one of them always goes on.
///
/// @param reader  Its number.
/// @return False if there was none, or the others have to go on first.
static bool read_square(const size_t reader) {
    AcquireSRWLockExclusive(&g_lock);
    Place* place = nearest_wanted(reader, !can_open());
    const uint32_t turn = place ? place->turn : 0; // once the lock is let go the place can be another square's
    if (place && !place->opening) {
        open_file(place);
    }
    while (still_wanted(place, turn) && !place->file && !is_closing()) {
        SleepConditionVariableSRW(&g_opened, &g_lock, INFINITE, 0);
    }
    if (!still_wanted(place, turn) || !place->file) {
        ReleaseSRWLockExclusive(&g_lock);
        return place != nullptr; // there is no such file, the place has gone to another square, or the game closes
    }
    SquareFile* file = place->file;
    InterlockedIncrement(&file->users);
    const WSModSquare square = place->square;
    ReleaseSRWLockExclusive(&g_lock);

    void* made = g_readers[reader]->read(file->file.bytes, file->file.size, square);

    AcquireSRWLockExclusive(&g_lock);
    if (place->turn == turn) {
        place->made[reader] = made;
        place->done[reader] = true;
        made = nullptr;
        bool all = true;
        for (size_t i = 0; i < g_reader_count; i++) {
            all = all && place->done[i];
        }
        if (all) {
            leave_file(place->file); // not the last: this thread is at it
            place->file = nullptr;
            place->state = PLACE_READ;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    leave_file(file);
    if (made) {
        g_readers[reader]->drop(made); // the place has gone to another square meanwhile
    }
    wsmod_map_squares_more(); // another file can be opened
    return true;
}

/// A reader's thread. Nothing waits for it, and it ends with the game.
///
/// @param number  The reader's.
/// @return Never.
static DWORD WINAPI read_loop(void* number) {
    const size_t reader = (uintptr_t)number;
    uint32_t seen = 0;
    for (;;) {
        bool any = true;
        while (any && begin_work()) {
            any = read_square(reader) || read_more();
            if (!any && g_readers[reader]->rest) {
                g_readers[reader]->rest();
            }
            end_work();
        }
        wait_for_more(&seen);
    }
    return 0;
}

/// Hands out a square that was read. The lock is not held: only this thread takes a place on from PLACE_READ.
///
/// @return False if none was.
static bool put_square() {
    void* made[WSMOD_MOST_SQUARE_READERS] = {};
    bool again[WSMOD_MOST_SQUARE_READERS] = {};
    size_t number = 0;
    AcquireSRWLockExclusive(&g_lock);
    while (number < WSMOD_SQUARES && g_places[number].state != PLACE_READ) {
        number++;
    }
    if (number < WSMOD_SQUARES) {
        memcpy(made, g_places[number].made, sizeof made);
        memcpy(again, g_places[number].again, sizeof again);
        memset(g_places[number].made, 0, sizeof made);
        memset(g_places[number].again, 0, sizeof again);
        g_places[number].state = PLACE_THERE;
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (number == WSMOD_SQUARES) {
        return false;
    }
    for (size_t i = 0; i < g_reader_count; i++) {
        if (made[i]) {
            g_readers[i]->put(number, g_places[number].square, made[i]);
        }
        else if (again[i]) {
            g_readers[i]->clear(number);
        }
    }
    return true;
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

/// Starts the readers, a thread for each, and the helpers. Without these the others do all themselves.
///
/// @param context  The game's immediate context.
/// @return False if there is no reader or it cannot be (logged).
static bool start(ID3D11DeviceContext* context) {
    uint32_t threads = 0;
    for (size_t i = 0; i < g_reader_count; i++) {
        g_reading[i] = g_readers[i]->start(context);
    }
    for (uint32_t i = 0; i < g_reader_count; i++) {
        if (g_reading[i] && !start_thread(read_loop, i)) {
            wsmod_log("game/map_squares: could not start a thread that reads the land: none is read");
            return false;
        }
        threads += g_reading[i];
    }
    const uint32_t helpers = g_threads > threads + USUAL_HELPERS ? g_threads - threads : USUAL_HELPERS;
    for (uint32_t i = 0; i < helpers && threads > 0; i++) {
        (void)start_thread(help_loop, i);
    }
    return threads > 0;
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
        leave_file(place->file);
        place->file = nullptr;
        place->opening = false;
        place->turn++;
        place->square = square;
        place->state = g_name[0] != 0 ? PLACE_WANTED : PLACE_EMPTY;
        for (size_t k = 0; k < g_reader_count; k++) {
            place->done[k] = !g_reading[k];
            place->again[k] = false;
        }
        any = any || place->state == PLACE_WANTED;
    }
    return any;
}

/// Whether a square is there, though some reader may read it again. The lock is held.
///
/// @param place  Its place.
/// @return True if so.
static bool is_there(const Place* place) {
    bool again = false;
    for (size_t i = 0; i < g_reader_count; i++) {
        again = again || place->again[i];
    }
    return again || place->state == PLACE_THERE;
}

/// As if it had not read them. What any thread is at of these squares is dropped, and begun again.
void wsmod_map_squares_read_again(const WSModSquareReader* reader) {
    size_t number = 0;
    while (number < g_reader_count && g_readers[number] != reader) {
        number++;
    }
    if (number == g_reader_count || !g_reading[number]) {
        return;
    }
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        Place* place = &g_places[i];
        if (place->state == PLACE_EMPTY) {
            continue;
        }
        if (place->made[number]) {
            reader->drop(place->made[number]);
            place->made[number] = nullptr;
        }
        place->again[number] = place->again[number] || place->state == PLACE_THERE;
        leave_file(place->file);
        place->file = nullptr;
        place->opening = false;
        place->turn++;
        place->done[number] = false;
        place->state = PLACE_WANTED;
    }
    ReleaseSRWLockExclusive(&g_lock);
    wsmod_map_squares_more();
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
        if (is_there(place) || place->state == PLACE_EMPTY) {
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
/// square a frame, or more while a loading screen is up. They count as there from the next frame on.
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
    if (!usable || !scene || !wsmod_memory_read((uintptr_t)scene + WSMOD_SCENE_MIDDLE, camera, sizeof camera)) {
        return;
    }
    const bool in_the_middle = camera[0] == 0.0f && camera[2] == 0.0f;
    const bool on_map = fabsf(camera[0]) < MOST_M && fabsf(camera[2]) < MOST_M; // not if it is not a number
    if (in_the_middle || !on_map) {
        return;
    }
    WSModSquare first;
    wsmod_squares_around(camera[0], camera[2], &first);
    AcquireSRWLockExclusive(&g_lock);
    g_middle = wsmod_square_at(camera[0], camera[2]);
    bool more = g_paused;
    g_paused = false;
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
        more = hand_out(another_map) || more;
    }
    look_there(camera);
    ReleaseSRWLockExclusive(&g_lock);
    if (more) {
        wsmod_map_squares_more();
    }
    const int most = is_hurried() ? HURRIED_PUTS : 1;
    for (int i = 0; i < most && put_square(); i++) {}
}

/// Each thread finishes what it is at, then waits.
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
