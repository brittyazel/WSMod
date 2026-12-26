// test_map_squares.c - host test of `game/map_squares`, on a map made up here
//
// Two readers get every square, each on a thread of its own and one after the other, while others open the files, and
// both have the same square put. The camera goes on and the map changes while they are at it. Then what is left for
// later never ends, and the threads at it are counted: a few help at any time, all of them only while a loading screen
// is up.
//
// Built with ThreadSanitizer, on what tests/support/windows has of Windows. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/game_file.h"
#include "platform/game/image.h"
#include "platform/game/map_squares.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>
#include <time.h>

/// How many threads there are to be, and how many of them are at work at any time: two read, and two help.
#define THREADS 8
#define USUAL 4
#define READERS 2

static atomic_ullong g_now_ms = 100000;
static atomic_bool g_any_work;
static atomic_int g_at_it; ///< How many threads are.

uint64_t GetTickCount64() {
    return atomic_load(&g_now_ms);
}

// the game's: a scene, which has a map, which has a class; and where the scene is seen from
static uint8_t g_scene[0x400];
static uint8_t g_map[0x500];
static const char CLASS;

bool wsmod_memory_read(const uint64_t address, void* out, const size_t size) {
    memcpy(out, (const void*)(uintptr_t)address, size);
    return true;
}

void* wsmod_game_image_rva_to_ptr([[maybe_unused]] uint32_t rva, [[maybe_unused]] size_t size) {
    return (void*)&CLASS;
}

static atomic_int g_open; ///< How many files are.
static atomic_int g_most_open;
static atomic_int g_opened; ///< How many were.

/// Works a number out of a file's name.
static uint32_t number_of(const uint16_t* name) {
    uint32_t number = 0;
    for (size_t i = 0; name[i] != 0; i++) {
        number = number * 31 + name[i];
    }
    return number;
}

/// A file has the number of its name; one of seven is not there.
WSModGameFile wsmod_game_file_open(const uint16_t* name) {
    const uint32_t number = number_of(name);
    const WSModGameFile none = {};
    if (number % 7 == 0) {
        return none;
    }
    const int open = atomic_fetch_add(&g_open, 1) + 1;
    int most = atomic_load(&g_most_open);
    while (open > most && !atomic_compare_exchange_weak(&g_most_open, &most, open)) {
    }
    atomic_fetch_add(&g_opened, 1);
    const struct timespec time = {.tv_nsec = 300000};
    (void)thrd_sleep(&time, nullptr);
    uint32_t* bytes = malloc(sizeof *bytes);
    *bytes = number;
    const WSModGameFile file = {.bytes = bytes, .size = sizeof *bytes, .buffer = bytes};
    return file;
}

void wsmod_game_file_close(const WSModGameFile* file) {
    if (file->buffer) {
        atomic_fetch_sub(&g_open, 1);
        free(file->buffer);
    }
}

void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// What a reader makes of a square.
typedef struct {
    WSModSquare square;
    uint32_t number; ///< Its file's.
} Made;

/// A reader's.
typedef struct {
    atomic_int at_once; ///< How many threads are in its read.
    atomic_int made; ///< How many there are: neither put nor dropped.
    Made* there[WSMOD_SQUARES]; ///< Only the main thread uses it.
} Reader;

static Reader g_seen[READERS];

/// Waits.
static void rest(const long ms) {
    const struct timespec time = {.tv_nsec = ms * 1000000};
    (void)thrd_sleep(&time, nullptr);
}

/// Reads a square for a reader.
static void* read_for(Reader* reader, const void* file, const size_t size, const WSModSquare square) {
    CHECK(atomic_fetch_add(&reader->at_once, 1) == 0 && size == sizeof(uint32_t));
    Made* made = malloc(sizeof *made);
    made->square = square;
    const struct timespec time = {.tv_nsec = reader == g_seen ? 100000 : 500000};
    (void)thrd_sleep(&time, nullptr);
    memcpy(&made->number, file, sizeof made->number); // it is still open
    atomic_fetch_add(&reader->made, 1);
    atomic_fetch_sub(&reader->at_once, 1);
    return made;
}

static void* read_first(const void* file, const size_t size, const WSModSquare square) {
    return read_for(&g_seen[0], file, size, square);
}

static void* read_second(const void* file, const size_t size, const WSModSquare square) {
    return read_for(&g_seen[1], file, size, square);
}

static void drop_first(void* made) {
    atomic_fetch_sub(&g_seen[0].made, 1);
    free(made);
}

static void drop_second(void* made) {
    atomic_fetch_sub(&g_seen[1].made, 1);
    free(made);
}

/// Puts a square, which is the one it was read for, of the map there is now.
static void put_for(Reader* reader, const size_t place, const WSModSquare square, Made* made) {
    uint16_t name[WSMOD_SQUARE_NAME_MAX];
    CHECK(wsmod_square_file_name((const uint16_t*)(g_map + 0x10), (const uint16_t*)(g_map + 0x218), square, name));
    CHECK(made->number == number_of(name));
    CHECK(!reader->there[place] && made->square.column == square.column && made->square.row == square.row);
    reader->there[place] = made;
}

static void put_first(const size_t place, const WSModSquare square, void* made) {
    put_for(&g_seen[0], place, square, made);
}

static void put_second(const size_t place, const WSModSquare square, void* made) {
    put_for(&g_seen[1], place, square, made);
}

static void clear_first(const size_t place) {
    if (g_seen[0].there[place]) {
        drop_first(g_seen[0].there[place]);
        g_seen[0].there[place] = nullptr;
    }
}

static void clear_second(const size_t place) {
    if (g_seen[1].there[place]) {
        drop_second(g_seen[1].there[place]);
        g_seen[1].there[place] = nullptr;
    }
}

/// Goes to a place on the map.
static void go_to(const float east, const float south) {
    const float at[3] = {east, -900.0f, south};
    memcpy(g_scene + 0x360, at, sizeof at);
}

/// Draws frames until all squares are there.
static void wait_for_all() {
    int frames = 0;
    do {
        wsmod_map_squares_update(nullptr, g_scene);
        rest(1);
        frames++;
    } while (!wsmod_map_squares_there().all && frames < 5000);
    CHECK(frames < 5000);
}

/// What each has is the same, and nothing else is left of what was read.
static void check_all() {
    int count = 0;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        const Made* first = g_seen[0].there[i];
        const Made* second = g_seen[1].there[i];
        CHECK(!first == !second && (!first || first->number == second->number));
        count += first != nullptr;
    }
    CHECK(count > 70 && count < 100); // some have no file
    rest(5);
    CHECK(atomic_load(&g_seen[0].made) == count && atomic_load(&g_seen[1].made) == count);
    CHECK(atomic_load(&g_open) == 0 && atomic_load(&g_most_open) > 1 && atomic_load(&g_most_open) <= 10);
}

/// Every square is read, its file opened once for both, also when the camera goes on and the map changes on the way.
static void test_squares() {
    static const uint16_t folder[] = u"Map\\Eastern";
    static const uint16_t name[] = u"Eastern";
    const void* class = &CLASS;
    const uint8_t* map = g_map;
    memcpy(g_map, &class, sizeof class);
    memcpy(g_map + 0x10, folder, sizeof folder);
    memcpy(g_map + 0x218, name, sizeof name);
    memcpy(g_scene + 0x20, &map, sizeof map);
    go_to(4000.0f, -4000.0f);
    wait_for_all();
    check_all();
    CHECK(atomic_load(&g_opened) <= 100);
    for (int i = 0; i < 40; i++) { // on before all is there
        go_to(4000.0f - 700.0f * (float)i, -4000.0f + 300.0f * (float)(i % 5));
        for (int frame = 0; frame < i % 7; frame++) {
            wsmod_map_squares_update(nullptr, g_scene);
            rest(1);
        }
    }
    for (int i = 0; i < 60; i++) { // another map, while the last one's are read
        g_map[0x218] ^= 1;
        atomic_fetch_add(&g_now_ms, 200);
        wsmod_map_squares_update(nullptr, g_scene);
        rest(1 + i % 3);
    }
    wait_for_all();
    check_all();
}

/// Can always start.
static bool start([[maybe_unused]] ID3D11DeviceContext* context) {
    return true;
}

/// Takes a few milliseconds, and there is always more.
static bool read_more() {
    if (!atomic_load(&g_any_work)) {
        return false;
    }
    atomic_fetch_add(&g_at_it, 1);
    rest(5);
    atomic_fetch_sub(&g_at_it, 1);
    return true;
}

/// Counts the most threads that are at it at once within a tenth of a second.
static int most_at_it() {
    int most = 0;
    for (int i = 0; i < 100; i++) {
        const int now = atomic_load(&g_at_it);
        most = now > most ? now : most;
        rest(1);
    }
    return most;
}

/// A few threads help at any time, all only while a loading screen is up.
static void test_threads() {
    CHECK(most_at_it() == 0);
    atomic_store(&g_any_work, true);
    wsmod_map_squares_more();
    CHECK(most_at_it() == USUAL);
    wsmod_map_squares_hurry(); // wakes the others, though there is nothing new to do
    CHECK(most_at_it() == THREADS);
    atomic_fetch_add(&g_now_ms, 1500);
    wsmod_map_squares_hurry(); // the next frame of a loading screen
    atomic_fetch_add(&g_now_ms, 1500);
    rest(20); // those that would stop have
    CHECK(most_at_it() == THREADS);
    atomic_fetch_add(&g_now_ms, 1000); // the screen is gone
    rest(20);
    CHECK(most_at_it() == USUAL);
    wsmod_map_squares_hurry(); // and there is another
    CHECK(most_at_it() == THREADS);
    atomic_store(&g_any_work, false);
    rest(20);
    CHECK(most_at_it() == 0);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static const WSModSquareReader first = {
            .start = start, .read = read_first, .drop = drop_first, .put = put_first, .clear = clear_first,
            .read_more = read_more,
        };
    static const WSModSquareReader second = {
            .start = start, .read = read_second, .drop = drop_second, .put = put_second, .clear = clear_second,
        };
    CHECK(wsmod_map_squares_read_for(&first) && wsmod_map_squares_read_for(&second));
    wsmod_map_squares_threads(THREADS);
    wsmod_map_squares_hurry(); // before there are any
    test_squares();
    atomic_fetch_add(&g_now_ms, 10000);
    test_threads();
    return check_report();
}
